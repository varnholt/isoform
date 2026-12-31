#include "editor/modelingtools.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/creationsteps.h"
#include "core/cutterfit.h"
#include "core/partobject.h"
#include "core/surfaceframe.h"
#include "core/units.h"
#include "editor/autoskeletoncommand.h"
#include "editor/curverepeattool.h"
#include "editor/curvetubetool.h"
#include "editor/editorextensions.h"
#include "editor/groundtools.h"
#include "editor/outlineediting.h"
#include "editor/scenecommands.h"
#include "editor/skeletonediting.h"
#include "editor/surfacefixtool.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float min_drag_mm = 0.1f;  // a release closer than this to the press is a click, not a footprint
constexpr float min_height_mm = 0.1f;
constexpr float parallel_epsilon = 1e-4f;  // below this the ray runs along the plane or the height axis
constexpr float label_offset = 16.0f;      // label distance from the cursor, so it does not hide what is measured
constexpr float marker_radius = 4.0f;
constexpr float line_thickness = 2.0f;
constexpr float label_background_alpha = 0.75f;
constexpr float normal_probe_pixels = 3.0f;   // how far apart the surface points are that give the normal under the cursor
constexpr float depth_jump_factor = 4.0f;     // a neighbour this many times further than the nearest one lies across an edge
constexpr float marker_normal_share = 0.06f;  // the drawn normal's length, as a share of the distance to the camera

std::optional<glm::vec3> hitPlane(const ViewportInput& input, float plane_z)
{
   if (std::abs(input.ray_direction.z) < parallel_epsilon)
   {
      return std::nullopt;
   }
   const float t = (plane_z - input.ray_origin.z) / input.ray_direction.z;
   if (t < 0.0f)
   {
      return std::nullopt;
   }
   return input.ray_origin + input.ray_direction * t;
}

std::optional<ImVec2> toScreen(const ViewportInput& input, const glm::vec3& point)
{
   const auto at = input.toScreen(point);
   return at ? std::optional<ImVec2>(ImVec2{at->x, at->y}) : std::nullopt;
}

void drawLabel(ImDrawList& draw, ImVec2 at, const std::string& text)
{
   const ImVec2 size = ImGui::CalcTextSize(text.c_str());
   const ImVec2 padding = ImGui::GetStyle().FramePadding;
   draw.AddRectFilled(
      {at.x - padding.x, at.y - padding.y},
      {at.x + size.x + padding.x, at.y + size.y + padding.y},
      theme::color(theme::colors().app_background, label_background_alpha),
      ImGui::GetStyle().FrameRounding
   );
   draw.AddText(at, theme::color(theme::colors().text), text.c_str());
}

bool cancelPressed(const ViewportInput& input)
{
   return ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (input.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right));
}

/// \brief returns true when lengths snap to the grid while creating; Ctrl is taken by the square base.
bool createSnaps(const EditorContext& context)
{
   return context.settings.snap_enabled && (context.settings.grid_snap_mm > 0.0f);
}

float snapLength(const EditorContext& context, float length)
{
   return createSnaps(context) ? (std::round(length / context.settings.grid_snap_mm) * context.settings.grid_snap_mm) : length;
}

glm::vec3 snapPoint(const EditorContext& context, glm::vec3 point)
{
   point.x = snapLength(context, point.x);
   point.y = snapLength(context, point.y);
   return point;
}

}  // namespace

namespace modelingtools
{
std::optional<SurfaceHit> surfaceHit(const ViewportInput& input)
{
   if (!input.surface_at)
   {
      return std::nullopt;
   }
   const auto centre = input.surface_at(input.mouse);
   if (!centre)
   {
      return std::nullopt;
   }
   const auto at = [&](float x, float y) { return input.surface_at(input.mouse + glm::vec2(x, y)); };
   const float probe = theme::px(normal_probe_pixels);
   const std::array<std::optional<glm::vec3>, 4> around = {at(probe, 0.0f), at(-probe, 0.0f), at(0.0f, -probe), at(0.0f, probe)};
   float nearest = 0.0f;
   for (const auto& point : around)
   {
      const float distance = point ? glm::length(*point - *centre) : 0.0f;
      nearest = ((distance > 0.0f) && ((nearest == 0.0f) || (distance < nearest))) ? distance : nearest;
   }
   const auto normal = surfaceframe::normalFromNeighbours(
      *centre, around[0], around[1], around[2], around[3], input.ray_direction, depth_jump_factor * nearest
   );
   if (!normal)
   {
      return std::nullopt;
   }
   return SurfaceHit{*centre, *normal};
}

}  // namespace modelingtools

namespace
{
using modelingtools::SurfaceHit;
using modelingtools::surfaceHit;

/// \brief draws where a shape will sit: a ring on the surface and its normal.
void drawSurfaceMarker(const ViewportInput& input, ImDrawList& draw, const SurfaceHit& hit)
{
   const float length = marker_normal_share * glm::length(hit.position - input.ray_origin);
   const auto base = toScreen(input, hit.position);
   const auto tip = toScreen(input, hit.position + hit.normal * length);
   if (!base || !tip)
   {
      return;
   }
   const ImU32 color = theme::color(theme::colors().accent);
   draw.AddCircle(*base, theme::px(marker_radius) * 2.0f, color, 0, theme::px(line_thickness));
   draw.AddLine(*base, *tip, color, theme::px(line_thickness));
   draw.AddCircleFilled(*tip, theme::px(marker_radius), color);
}

/// \brief the parameter targets of a step, with the profile's lift modifier as an extra owner.
struct Step
{
   CreationStep step;
   bool on_lift = false;  //!< the targets belong to the lift modifier (Extrude) of a profile, not to the shape
};

/// \brief the label of the first parameter a step fills, e.g. "Radius 1".
std::string stepLabel(const NodeType& type, const NodeType* lift, const Step& step, bool second = false)
{
   const NodeType& owner = (step.on_lift && (lift != nullptr)) ? *lift : type;
   const auto& targets = second ? step.step.second_targets : step.step.targets;
   if (targets.empty())
   {
      return creationStepName(step.step.kind);
   }
   const ParameterSpec& spec = owner.parameters[static_cast<std::size_t>(targets.front().parameter)];
   std::string label = spec.label.empty() ? spec.name : spec.label;
   if (componentCount(spec.type) > 1)
   {
      label += std::string(" ") + "XYZ"[targets.front().component];
   }
   return label;
}

/// \brief drag creation as in 3ds Max: press and drag for the first step, then each further step follows the mouse
/// and a click sets it. The steps come from the node's `// @create` line.
class CreateTool
{
public:
   bool update(EditorContext& context, const ViewportInput& input)
   {
      if (!idle() && !context.tool_busy)
      {
         // The tool was switched off in the middle of a placement; that shape stays as it is.
         reset();
      }
      const NodeType* type = context.library.find(context.create_type_id);
      if (cancelPressed(input))
      {
         if (idle())
         {
            return false;
         }
         context.document.cancelPending();
         finish(context);
         return true;
      }
      if (type == nullptr)
      {
         return true;
      }
      // Measure every creation step in profile coordinates, including the extrusion height.
      if (idle())
      {
         _basis = (type->kind == NodeKind::Profile) ? profileplane::basisFor(context.profile_plane) : glm::mat3(1.0f);
         _on_surface = false;
         if (input.left_clicked && context.settings.surface_snap)
         {
            // AutoGrid: the shape is built on the plane that touches the surface, standing along its normal
            if (const auto hit = surfaceHit(input))
            {
               _basis = surfaceframe::frameFromNormal(hit->normal) * _basis;
               _on_surface = true;
            }
         }
      }
      ViewportInput local = input;
      local.ray_origin = glm::transpose(_basis) * input.ray_origin;
      local.ray_direction = glm::transpose(_basis) * input.ray_direction;
      if (idle())
      {
         if (input.left_clicked)
         {
            start(context, local, *type);
         }
         return true;
      }
      // a mouse outside the window has no ray: the shape keeps its last size instead of taking invalid numbers
      const auto finite = [](const glm::vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
      if (finite(local.ray_origin) && finite(local.ray_direction))
      {
         track(context, local);
         apply(context);
      }
      const bool step_done = (_step == 0) ? input.left_released : input.left_clicked;
      if (step_done)
      {
         if ((_step == 0) && (std::max(_values[0].x, _values[0].y) < min_drag_mm))
         {
            // A click without a drag creates nothing, as in 3ds Max.
            context.document.cancelPending();
            finish(context);
         }
         else if ((_step + 1) < _steps.size())
         {
            ++_step;
            _step_anchor = heightUnderRay(local);
         }
         else
         {
            finish(context);
         }
      }
      return true;
   }

   void drawOverlay(EditorContext& context, const ViewportInput& input, ImDrawList& draw) const
   {
      const NodeType* type = context.library.find(context.create_type_id);
      if (idle() && input.hovered && context.settings.surface_snap)
      {
         if (const auto hit = surfaceHit(input))
         {
            drawSurfaceMarker(input, draw, *hit);
         }
      }
      if (idle() || (type == nullptr) || _steps.empty())
      {
         return;
      }
      const NodeType* lift = liftType(context);
      const DisplayUnit unit = context.settings.display_unit;
      std::string text;
      for (std::size_t i = 0; (i <= _step) && (i < _steps.size()); ++i)
      {
         if (!text.empty())
         {
            text += "   ";
         }
         text += stepLabel(*type, lift, _steps[i]) + " " + formatLength(_values[i].x, unit);
         if (_steps[i].step.kind == CreationStepKind::Base)
         {
            text += "   " + stepLabel(*type, lift, _steps[i], true) + " " + formatLength(_values[i].y, unit);
         }
      }
      drawLabel(draw, {input.screen_origin.x + input.mouse.x + label_offset, input.screen_origin.y + input.mouse.y + label_offset}, text);
   }

   void drawOptions(EditorContext& context) const
   {
      const NodeType* type = context.library.find(context.create_type_id);
      if (type == nullptr)
      {
         ImGui::TextWrapped("Choose a shape in the Create panel first.");
         return;
      }
      ImGui::Text("Placing: %s", type->name.c_str());
      const std::vector<Step> steps = stepsFor(context, *type);
      if (steps.empty())
      {
         ImGui::TextWrapped("Click on the floor or a surface to place it. Change its size in the Properties panel.");
         return;
      }
      const NodeType* lift = liftType(context);
      for (std::size_t i = 0; i < steps.size(); ++i)
      {
         std::string what = stepLabel(*type, lift, steps[i]);
         if (steps[i].step.kind == CreationStepKind::Base)
         {
            what += " and " + stepLabel(*type, lift, steps[i], true);
         }
         ImGui::BulletText("%s: %s", (i == 0) ? "Press and drag" : "Move, then click", what.c_str());
      }
      ImGui::TextDisabled("Ctrl while dragging a base: square base. Esc or right-click cancels.");
      ImGui::TextDisabled("Snapping to the grid: %s", context.settings.snap_enabled ? "on" : "off");
      ImGui::Checkbox("Snap to surface", &context.settings.surface_snap);
      widgets::tooltip("Start on a surface to build the shape on it, standing along the surface normal (as 3ds Max AutoGrid)");
   }

private:
   bool idle() const
   {
      return _object_id == 0;
   }

   static const NodeType* liftType(const EditorContext& context)
   {
      const NodeType* extrude = context.library.find("extrude");
      return ((extrude != nullptr) && extrude->isLift()) ? extrude : nullptr;
   }

   /// \brief the node's steps; a profile also gets the height of its Extrude.
   static std::vector<Step> stepsFor(const EditorContext& context, const NodeType& type)
   {
      std::vector<Step> steps;
      for (const CreationStep& step : type.creation)
      {
         steps.push_back({step, false});
      }
      const NodeType* lift = liftType(context);
      if ((type.kind == NodeKind::Profile) && !steps.empty() && (lift != nullptr) && (lift->parameterIndex("height") >= 0))
      {
         CreationStep height;
         height.kind = CreationStepKind::Height;
         height.targets.push_back({lift->parameterIndex("height"), 0});
         steps.push_back({height, true});
      }
      return steps;
   }

   void start(EditorContext& context, const ViewportInput& input, const NodeType& type)
   {
      // On a surface the new shape stands on the height of the point under the cursor, otherwise on the floor.
      auto surface = input.surface_at ? input.surface_at(input.mouse) : std::nullopt;
      if (surface)
      {
         *surface = glm::transpose(_basis) * *surface;
      }
      const float base = surface.has_value() ? surface->z : 0.0f;
      const std::optional<glm::vec3> point = surface.has_value() ? surface : hitPlane(input, base);
      if (!point.has_value())
      {
         return;
      }
      _start = snapPoint(context, *point);
      _start.z = base;
      _current = _start;
      _pivot = _start;
      _steps = stepsFor(context, type);
      _values.assign(std::max<std::size_t>(_steps.size(), 1), glm::vec2(0.0f));
      _step = 0;
      _object_id = modelingtools::createObject(context, type, context.create_mode, _basis * _start);
      if (_object_id == 0)
      {
         return;
      }
      if (_on_surface)
      {
         scenecommands::setWorldMatrix(
            context.document.scene(), _object_id, glm::translate(glm::mat4(1.0f), _basis * _start) * glm::mat4(_basis)
         );
      }
      if (_steps.empty())
      {
         // No creation steps: the shape is placed with its default size where the press was.
         reset();
         return;
      }
      context.tool_busy = true;
   }

   void reset()
   {
      _object_id = 0;
      _steps.clear();
   }

   void finish(EditorContext& context)
   {
      reset();
      context.tool_busy = false;
   }

   /// \brief measures the current step from the mouse.
   void track(const EditorContext& context, const ViewportInput& input)
   {
      const CreationStep& step = _steps[_step].step;
      switch (step.kind)
      {
         case CreationStepKind::Base:
         {
            if (const auto point = hitPlane(input, _start.z))
            {
               _current = snapPoint(context, *point);
            }
            glm::vec2 size = glm::abs(glm::vec2(_current - _start));
            if (input.ctrl)
            {
               // a square base grows from the press corner towards the cursor, as in 3ds Max
               const float side = std::max(size.x, size.y);
               _current.x = _start.x + std::copysign(side, _current.x - _start.x);
               _current.y = _start.y + std::copysign(side, _current.y - _start.y);
               size = {side, side};
            }
            _values[_step] = size;
            _pivot = glm::vec3((glm::vec2(_start) + glm::vec2(_current)) * 0.5f, _start.z);
            break;
         }
         case CreationStepKind::Radius:
         case CreationStepKind::Diameter:
         case CreationStepKind::Ring:
         {
            if (const auto point = hitPlane(input, _start.z))
            {
               _current = (_step == 0) ? snapPoint(context, *point) : *point;
            }
            float distance = glm::length(glm::vec2(_current - _pivot));
            if (step.kind == CreationStepKind::Ring)
            {
               distance = std::abs(distance - lastRadius());
            }
            else if (step.kind == CreationStepKind::Diameter)
            {
               distance *= 2.0f;
            }
            _values[_step].x = snapLength(context, distance);
            break;
         }
         case CreationStepKind::Height:
            _values[_step].x = std::max(snapLength(context, heightUnderRay(input) - _start.z), min_height_mm);
            break;
         case CreationStepKind::Length:
            _values[_step].x = snapLength(context, std::abs(heightUnderRay(input) - _step_anchor));
            break;
      }
   }

   float lastRadius() const
   {
      for (std::size_t i = _step; i-- > 0;)
      {
         if (_steps[i].step.kind == CreationStepKind::Radius)
         {
            return _values[i].x;
         }
      }
      return 0.0f;
   }

   /// \brief height of the point on the vertical line through the pivot that is closest to the mouse ray.
   float heightUnderRay(const ViewportInput& input) const
   {
      const glm::vec3 axis{0.0f, 0.0f, 1.0f};
      const glm::vec3 offset = _pivot - input.ray_origin;
      const float along = glm::dot(input.ray_direction, axis);
      const float denominator = 1.0f - along * along;
      if (denominator < parallel_epsilon)
      {
         return _step_anchor;
      }
      return _pivot.z + (glm::dot(offset, input.ray_direction) * along - glm::dot(offset, axis)) / denominator;
   }

   /// \brief writes every step measured so far into the shape and puts its pivot where the drag started. The scene is
   /// only marked changed when a value moved: while the mouse rests, the viewport can finish its picture.
   void apply(EditorContext& context)
   {
      SceneObject* object = context.document.scene().find(_object_id);
      if (object == nullptr)
      {
         return;
      }
      NodeInstance* lift = nullptr;
      for (NodeInstance& modifier : object->modifiers)
      {
         const NodeType* modifier_type = context.library.find(modifier.type_id);
         if ((modifier_type != nullptr) && modifier_type->isLift() && (modifier.type_id == "extrude"))
         {
            lift = &modifier;
         }
      }
      bool changed = false;
      const auto write = [&](const Step& step, const std::vector<ParameterTarget>& targets, float value)
      {
         // fillets and caps may be zero; sizes keep a sliver so the shape never vanishes while dragging
         value = (step.step.kind == CreationStepKind::Length) ? value : std::max(value, min_drag_mm);
         NodeInstance* owner = step.on_lift ? lift : &object->shape;
         if (owner == nullptr)
         {
            return;
         }
         for (const ParameterTarget& target : targets)
         {
            float& stored = owner->values[static_cast<std::size_t>(target.parameter)][target.component];
            changed = changed || (stored != value);
            stored = value;
         }
      };
      for (std::size_t i = 0; (i <= _step) && (i < _steps.size()); ++i)
      {
         write(_steps[i], _steps[i].step.targets, _values[i].x);
         write(_steps[i], _steps[i].step.second_targets, _values[i].y);
      }
      // Shapes keep their own pivot (the base centre for most, the centre for spheres), so it goes where the drag began.
      const glm::mat4 world = scenecommands::parentWorldMatrix(context.document.scene(), _object_id);
      const glm::vec3 position = glm::vec3(glm::inverse(world) * glm::vec4(_basis * _pivot, 1.0f));
      changed = changed || (object->transform.position != position);
      object->transform.position = position;
      if (changed)
      {
         context.document.touch();
      }
   }

   glm::mat3 _basis{1.0f};
   bool _on_surface = false;  //!< the shape is being built on a surface, turned to its normal
   int _object_id = 0;
   std::vector<Step> _steps;
   std::vector<glm::vec2> _values;  //!< measured per step; x is the value, y the depth of a base
   std::size_t _step = 0;
   glm::vec3 _start{0.0f};
   glm::vec3 _current{0.0f};
   glm::vec3 _pivot{0.0f};
   float _step_anchor = 0.0f;  //!< cursor height when a Length step began
};

/// \brief puts the selected object on the surface under the cursor, as 3ds Max's Select and Place: click a surface, or
/// drag over the model. The object's pivot goes onto the surface and, with Snap to surface on, its Z axis turns to the
/// normal. The object itself is never a target, so dragging over it keeps it where it last landed.
class PlaceTool
{
public:
   bool update(EditorContext& context, const ViewportInput& input)
   {
      if (cancelPressed(input))
      {
         if (!_dragging)
         {
            return false;
         }
         context.document.cancelPending();
         stopDragging(context);
         return true;
      }
      const int target = context.document.primary();
      _hover.reset();
      if (input.hovered && (context.document.scene().find(target) != nullptr) && !over(context, input, target))
      {
         _hover = surfaceHit(input);
      }
      if (input.left_clicked && _hover)
      {
         _dragging = true;
         context.tool_busy = true;
      }
      if (_dragging && _hover)
      {
         place(context, target, *_hover);
      }
      if (_dragging && (input.left_released || !input.left_down))
      {
         stopDragging(context);
      }
      return true;
   }

   void drawOverlay(const ViewportInput& input, ImDrawList& draw) const
   {
      if (_hover)
      {
         drawSurfaceMarker(input, draw, *_hover);
      }
   }

   static void drawOptions(EditorContext& context)
   {
      if (context.document.scene().find(context.document.primary()) == nullptr)
      {
         ImGui::TextWrapped("Select the object to place first.");
      }
      ImGui::BulletText("Click a surface: the selected object moves there");
      ImGui::BulletText("Drag over the model: it slides along the surfaces");
      ImGui::Checkbox("Snap to surface", &context.settings.surface_snap);
      widgets::tooltip("On: the object also turns so its Z axis follows the surface normal. Off: it keeps its rotation.");
      ImGui::TextDisabled("Esc or right-click stops.");
   }

private:
   /// \brief returns true when the cursor is over the target or one of its members, which cannot be a place to land.
   static bool over(const EditorContext& context, const ViewportInput& input, int target)
   {
      const Scene& scene = context.document.scene();
      for (int id = input.object_at ? input.object_at(input.mouse) : -1; id > 0;)
      {
         if (id == target)
         {
            return true;
         }
         const SceneObject* parent = scenecommands::parentOf(scene, id);
         id = (parent != nullptr) ? parent->id : 0;
      }
      return false;
   }

   static void place(EditorContext& context, int target, const SurfaceHit& hit)
   {
      Scene& scene = context.document.scene();
      const Transform current = Transform::fromMatrix(scene.worldMatrix(target));
      Transform placed = current;
      placed.position = glm::vec3(0.0f);
      glm::mat4 world = glm::translate(glm::mat4(1.0f), hit.position);
      if (context.settings.surface_snap)
      {
         placed.rotation_degrees = glm::vec3(0.0f);
         world *= glm::mat4(surfaceframe::frameFromNormal(hit.normal));
      }
      scenecommands::setWorldMatrix(scene, target, world * placed.toParent());
      context.document.touch();
   }

   void stopDragging(EditorContext& context)
   {
      _dragging = false;
      context.tool_busy = false;
   }

   std::optional<SurfaceHit> _hover;
   bool _dragging = false;
};

/// \brief measures between two picked surface points.
class MeasureTool
{
public:
   bool update(EditorContext&, const ViewportInput& input)
   {
      if (cancelPressed(input))
      {
         if (_points.empty())
         {
            return false;
         }
         _points.clear();
         return true;
      }
      _hover = input.hovered ? pick(input) : std::nullopt;
      if (input.left_clicked && _hover.has_value())
      {
         if (_points.size() == 2)
         {
            _points.clear();
         }
         _points.push_back(*_hover);
      }
      return true;
   }

   void drawOverlay(EditorContext& context, const ViewportInput& input, ImDrawList& draw) const
   {
      std::vector<glm::vec3> points = _points;
      if ((points.size() == 1) && _hover.has_value())
      {
         points.push_back(*_hover);
      }
      for (const glm::vec3& point : points)
      {
         if (const auto at = toScreen(input, point))
         {
            draw.AddCircleFilled(*at, theme::px(marker_radius), theme::color(theme::colors().accent));
         }
      }
      if (points.size() < 2)
      {
         return;
      }
      const auto from = toScreen(input, points[0]);
      const auto to = toScreen(input, points[1]);
      if (!from.has_value() || !to.has_value())
      {
         return;
      }
      draw.AddLine(*from, *to, theme::color(theme::colors().accent), theme::px(line_thickness));
      const ImVec2 middle{(from->x + to->x) * 0.5f + label_offset, (from->y + to->y) * 0.5f + label_offset};
      drawLabel(draw, middle, describe(context, points[0], points[1]));
   }

   void drawOptions(EditorContext& context)
   {
      ImGui::TextWrapped("Click two points on the model. A third click starts a new measurement. Esc clears it.");
      if (_points.size() == 2)
      {
         ImGui::TextUnformatted(describe(context, _points[0], _points[1]).c_str());
         if (ImGui::Button(ICON_FA_ERASER "  Clear"))
         {
            _points.clear();
         }
      }
   }

private:
   static std::optional<glm::vec3> pick(const ViewportInput& input)
   {
      if (input.surface_at)
      {
         if (const auto point = input.surface_at(input.mouse))
         {
            return point;
         }
      }
      return hitPlane(input, 0.0f);
   }

   static std::string describe(const EditorContext& context, const glm::vec3& a, const glm::vec3& b)
   {
      const DisplayUnit unit = context.settings.display_unit;
      const glm::vec3 delta = b - a;
      return "Distance " + formatLength(glm::length(delta), unit) + "\nX " + formatLength(delta.x, unit) + "   Y " +
             formatLength(delta.y, unit) + "   Z " + formatLength(delta.z, unit);
   }

   std::vector<glm::vec3> _points;
   std::optional<glm::vec3> _hover;
};
}  // namespace

namespace modelingtools
{
int applyPattern(EditorContext& context, const NodeType& pattern, int object_id, const glm::vec3& world_position)
{
   auto& scene = context.document.scene();
   if (auto* object = scene.find(object_id); (object != nullptr) && applyRelief(*object, pattern, context.library))
   {
      context.document.select(object_id);
      context.document.touch();
      return object_id;
   }
   auto sample = reliefSample(scene, pattern, context.library);
   sample.transform.position = world_position;
   const int id = scene.insert(std::move(sample), scene.root().id, static_cast<int>(scene.root().children.size()));
   context.document.select(id);
   context.document.touch();
   return id;
}

int createObject(EditorContext& context, const NodeType& type, BooleanMode mode, const glm::vec3& world_position)
{
   const int id = scenecommands::createShape(context.document, context.library, type, mode, world_position);
   SceneObject* object = context.document.scene().find(id);
   const auto values = std::exchange(context.create_values, {});
   if ((object != nullptr) && !type.tags.empty())
   {
      dressPart(*object, context.library, values);
      context.document.touch();
   }
   if ((object == nullptr) || (type.kind != NodeKind::Profile))
   {
      return id;
   }
   object->transform.rotation_degrees = profileplane::rotationFor(context.profile_plane);
   // A profile alone is flat; Extrude makes it a solid right away, and stays editable on the stack.
   const NodeType* extrude = context.library.find("extrude");
   if (extrude == nullptr)
   {
      for (const NodeType* modifier : context.library.ofKind(NodeKind::Modifier))
      {
         if (modifier->isLift())
         {
            extrude = modifier;
            break;
         }
      }
   }
   if (extrude != nullptr)
   {
      object->modifiers.push_back(NodeInstance::fromType(*extrude));
      context.document.touch();
   }
   return id;
}

int createByClick(EditorContext& context, const NodeType& type, BooleanMode mode)
{
   Scene& scene = context.document.scene();
   const SceneObject* target = scene.find(context.document.primary());
   const bool stands_upright = (type.kind != NodeKind::Profile) || (context.profile_plane == profileplane::Plane::XY);
   if ((target == nullptr) || (mode != BooleanMode::Subtract) || !type.tags.empty() || !stands_upright || (context.scene_bounds == nullptr))
   {
      return createObject(context, type, mode, context.focus_point());
   }
   // after a hole, the next one goes into the same object: the nearest one above that is no cutter itself
   std::vector<glm::vec3> taken;
   const SceneObject* parent = scene.parentOf(target->id);
   if (parent != nullptr)
   {
      const auto& siblings = parent->children;
      auto at = std::ranges::find(siblings, target->id, &SceneObject::id) - siblings.begin();
      while ((at > 0) && (scenecommands::operationMode(siblings[static_cast<std::size_t>(at)], context.library) == BooleanMode::Subtract))
      {
         --at;
      }
      target = &siblings[static_cast<std::size_t>(at)];
      for (const SceneObject& sibling : siblings)
      {
         if (scenecommands::operationMode(sibling, context.library) == BooleanMode::Subtract)
         {
            taken.emplace_back(scenecommands::parentWorldMatrix(scene, sibling.id) * glm::vec4(sibling.transform.position, 1.0f));
         }
      }
   }
   const auto box = context.scene_bounds->boundsOf(target->id);
   if (!box || (target->kind == SceneObject::Kind::Light))
   {
      return createObject(context, type, mode, context.focus_point());
   }
   const int id = createObject(context, type, mode, context.focus_point());
   SceneObject* cutter = scene.find(id);
   if (cutter == nullptr)
   {
      return id;
   }
   float* lift = nullptr;
   if (type.kind == NodeKind::Profile)
   {
      const NodeType* extrude = cutter->modifiers.empty() ? nullptr : context.library.find(cutter->modifiers.back().type_id);
      const int height = (extrude != nullptr) ? extrude->parameterIndex("height") : -1;
      lift = (height >= 0) ? &cutter->modifiers.back().values[static_cast<std::size_t>(height)].x : nullptr;
   }
   const glm::vec3 position = cutterfit::fit(cutter->shape, type, *box, lift, taken);
   if (const glm::mat4 parent_world = scenecommands::parentWorldMatrix(scene, id); parent_world == glm::mat4(1.0f))
   {
      cutter->transform.position = position;
   }
   else
   {
      scenecommands::setWorldMatrix(scene, id, glm::translate(glm::mat4(1.0f), position));
   }
   context.document.touch();
   return id;
}
}  // namespace modelingtools

void registerModelingExtensions(EditorExtensions& extensions)
{
   auto create = std::make_shared<CreateTool>();
   ViewportToolExtension create_tool;
   create_tool.id = modelingtools::create_tool_id;
   create_tool.name = "Create by dragging";
   create_tool.icon = ICON_FA_PEN_RULER;
   create_tool.tooltip = "Drag on the floor or a surface to place the shape chosen in the Create panel";
   // The Create panel starts this tool; a toolbar button without a chosen shape would do nothing.
   create_tool.started_by_panel = true;
   create_tool.update = [create](EditorContext& context, const ViewportInput& input) { return create->update(context, input); };
   create_tool.draw_overlay = [create](EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   { create->drawOverlay(context, input, draw); };
   create_tool.draw_options = [create](EditorContext& context) { create->drawOptions(context); };
   extensions.addViewportTool(std::move(create_tool));

   auto place = std::make_shared<PlaceTool>();
   ViewportToolExtension place_tool;
   place_tool.id = modelingtools::place_tool_id;
   place_tool.name = "Move onto surface";
   place_tool.icon = ICON_FA_ARROWS_DOWN_TO_LINE;
   place_tool.tooltip = "Click or drag over a surface to put the selected object on it";
   place_tool.update = [place](EditorContext& context, const ViewportInput& input) { return place->update(context, input); };
   place_tool.draw_overlay = [place](EditorContext&, const ViewportInput& input, ImDrawList& draw) { place->drawOverlay(input, draw); };
   place_tool.draw_options = [](EditorContext& context) { PlaceTool::drawOptions(context); };
   extensions.addViewportTool(std::move(place_tool));

   auto measure = std::make_shared<MeasureTool>();
   ViewportToolExtension measure_tool;
   measure_tool.id = modelingtools::measure_tool_id;
   measure_tool.name = "Measure";
   measure_tool.icon = ICON_FA_RULER;
   measure_tool.shortcut = "M";
   measure_tool.show_in_toolbar = true;
   measure_tool.tooltip = "Click two points to see the distance and the offset along X, Y and Z";
   measure_tool.update = [measure](EditorContext& context, const ViewportInput& input) { return measure->update(context, input); };
   measure_tool.draw_overlay = [measure](EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   { measure->drawOverlay(context, input, draw); };
   measure_tool.draw_options = [measure](EditorContext& context) { measure->drawOptions(context); };
   extensions.addViewportTool(std::move(measure_tool));

   outlineediting::addEditPointsTool(extensions);
   skeletonediting::addEditBallsTool(extensions);
   autoskeletoncommand::addConvertToSkeleton(extensions);
   curvetubetool::addCurveTubeTool(extensions);
   curverepeattool::addCurveRepeatTool(extensions);
   surfacefixtool::addSurfaceFixTool(extensions);
   groundtools::addGroundTools(extensions);
}
