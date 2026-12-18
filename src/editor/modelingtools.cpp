#include "editor/modelingtools.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/units.h"
#include "editor/editorextensions.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"

namespace
{
constexpr float min_drag_mm = 0.1f;  // a release closer than this to the press is a click, not a footprint
constexpr float min_height_mm = 0.1f;
constexpr float parallel_epsilon = 1e-4f;  // below this the ray runs along the plane or the height axis
constexpr float label_offset = 16.0f;      // label distance from the cursor, so it does not hide what is measured
constexpr float marker_radius = 4.0f;
constexpr float line_thickness = 2.0f;
constexpr float label_background_alpha = 0.75f;

// Names of the parameters drag creation fills, in order of preference.
constexpr std::array radius_names{"radius", "bottom_radius", "major_radius"};
constexpr std::array height_names{"height", "thickness", "length", "depth"};
constexpr std::array width_names{"base", "size", "width"};

/// \brief the lengths a drag produced, mapped onto a node's parameters by name and unit.
struct DragSizes
{
   float width = 0.0f;   //!< along X
   float depth = 0.0f;   //!< along Y
   float radius = 0.0f;  //!< distance from the press to the cursor
   std::optional<float> height;
};

int findLength(const NodeType& type, const auto& names, ParameterType value_type)
{
   for (const char* name : names)
   {
      const int index = type.parameterIndex(name);
      if ((index >= 0) && (type.parameters[static_cast<std::size_t>(index)].unit == ParameterUnit::Length) &&
          (type.parameters[static_cast<std::size_t>(index)].type == value_type))
      {
         return index;
      }
   }
   return -1;
}

/// \brief how a node's footprint is dragged: from its centre (radius) or corner to corner (width and depth).
bool isRadial(const NodeType& type)
{
   return (findLength(type, radius_names, ParameterType::Float) >= 0) && (findLength(type, width_names, ParameterType::Vec3) < 0);
}

/// \brief returns true when a node has a height the second drag phase can set.
bool hasHeight(const NodeType& type)
{
   return (findLength(type, height_names, ParameterType::Float) >= 0) || (findLength(type, width_names, ParameterType::Vec3) >= 0) ||
          (type.parameterIndex("radii") >= 0);
}

/// \brief writes the dragged sizes into the matching parameters; the others keep their defaults.
/// \return the height the node ends up with, so it can sit on the plane
float applySizes(NodeInstance& instance, const NodeType& type, const DragSizes& sizes)
{
   float height = 0.0f;
   const int radius = findLength(type, radius_names, ParameterType::Float);
   if (radius >= 0)
   {
      instance.values[static_cast<std::size_t>(radius)].x = sizes.radius;
      height = 2.0f * sizes.radius;
   }
   const int box = findLength(type, width_names, ParameterType::Vec3);
   if (box >= 0)
   {
      glm::vec3& value = instance.values[static_cast<std::size_t>(box)];
      value = {sizes.width, sizes.depth, sizes.height.value_or(value.z)};
      height = value.z;
   }
   const int slab = findLength(type, width_names, ParameterType::Vec2);
   if (slab >= 0)
   {
      instance.values[static_cast<std::size_t>(slab)] = {sizes.width, sizes.depth, 0.0f};
   }
   const int side = findLength(type, width_names, ParameterType::Float);
   if ((side >= 0) && (radius < 0))
   {
      instance.values[static_cast<std::size_t>(side)].x = std::max(sizes.width, sizes.depth);
   }
   const int radii = type.parameterIndex("radii");
   if (radii >= 0)
   {
      glm::vec3& value = instance.values[static_cast<std::size_t>(radii)];
      value = {sizes.width * 0.5f, sizes.depth * 0.5f, sizes.height.has_value() ? (*sizes.height * 0.5f) : value.z};
      height = 2.0f * value.z;
   }
   const int tall = findLength(type, height_names, ParameterType::Float);
   if (tall >= 0)
   {
      float& value = instance.values[static_cast<std::size_t>(tall)].x;
      value = sizes.height.value_or(value);
      height = value;
   }
   return height;
}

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

glm::vec3 snapped(const EditorContext& context, const ViewportInput& input, glm::vec3 point)
{
   // Ctrl inverts snapping, as it does for the gizmo.
   if ((context.settings.snap_enabled != input.ctrl) && (context.settings.grid_snap_mm > 0.0f))
   {
      const float step = context.settings.grid_snap_mm;
      point.x = std::round(point.x / step) * step;
      point.y = std::round(point.y / step) * step;
   }
   return point;
}

float snappedLength(const EditorContext& context, const ViewportInput& input, float length)
{
   if ((context.settings.snap_enabled != input.ctrl) && (context.settings.grid_snap_mm > 0.0f))
   {
      return std::round(length / context.settings.grid_snap_mm) * context.settings.grid_snap_mm;
   }
   return length;
}

std::optional<ImVec2> toScreen(const ViewportInput& input, const glm::vec3& point)
{
   const glm::vec4 clip = input.view_projection * glm::vec4(point, 1.0f);
   if (clip.w <= 0.0f)
   {
      return std::nullopt;
   }
   const glm::vec2 ndc = glm::vec2(clip) / clip.w;
   return ImVec2{
      input.screen_origin.x + (ndc.x + 1.0f) * 0.5f * input.viewport_size.x,
      input.screen_origin.y + (1.0f - ndc.y) * 0.5f * input.viewport_size.y
   };
}

void drawLabel(ImDrawList& draw, ImVec2 at, const std::string& text)
{
   const ImVec2 size = ImGui::CalcTextSize(text.c_str());
   const ImVec2 padding = ImGui::GetStyle().FramePadding;
   draw.AddRectFilled(
      {at.x - padding.x, at.y - padding.y},
      {at.x + size.x + padding.x, at.y + size.y + padding.y},
      theme::color(theme::app_background, label_background_alpha),
      ImGui::GetStyle().FrameRounding
   );
   draw.AddText(at, theme::color(theme::text), text.c_str());
}

bool cancelPressed(const ViewportInput& input)
{
   return ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (input.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right));
}

/// \brief drag creation: press and drag sets the footprint, moving after the release sets the height, a click finishes.
class CreateTool
{
public:
   bool update(EditorContext& context, const ViewportInput& input)
   {
      if ((_phase != Phase::Idle) && !context.tool_busy)
      {
         // The tool was switched off in the middle of a placement; that shape stays as it is.
         _phase = Phase::Idle;
      }
      const NodeType* type = context.library.find(context.create_type_id);
      if (cancelPressed(input))
      {
         if (_phase == Phase::Idle)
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
      switch (_phase)
      {
         case Phase::Idle:
            if (input.left_clicked)
            {
               start(context, input, *type);
            }
            break;
         case Phase::Footprint:
            if (const auto point = hitPlane(input, _start.z))
            {
               _current = snapped(context, input, *point);
            }
            apply(context, *type);
            if (input.left_released)
            {
               if (glm::length(glm::vec2(_current - _start)) < min_drag_mm)
               {
                  context.document.cancelPending();
                  finish(context);
               }
               else if (hasHeight(*type) || (type->kind == NodeKind::Profile))
               {
                  _phase = Phase::Height;
               }
               else
               {
                  finish(context);
               }
            }
            break;
         case Phase::Height:
            _height = std::max(snappedLength(context, input, heightUnderRay(input)), min_height_mm);
            apply(context, *type);
            if (input.left_clicked)
            {
               finish(context);
            }
            break;
      }
      return true;
   }

   void drawOverlay(EditorContext& context, const ViewportInput& input, ImDrawList& draw) const
   {
      if (_phase == Phase::Idle)
      {
         return;
      }
      const DisplayUnit unit = context.settings.display_unit;
      std::string text;
      const NodeType* type = context.library.find(context.create_type_id);
      if ((type != nullptr) && isRadial(*type))
      {
         text = "R " + formatLength(radius(), unit);
      }
      else
      {
         const glm::vec2 footprint = glm::abs(glm::vec2(_current - _start));
         text = formatLength(footprint.x, unit) + " x " + formatLength(footprint.y, unit);
      }
      if (_phase == Phase::Height)
      {
         text += "   H " + formatLength(_height, unit);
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
      ImGui::TextWrapped(
         "1. Press and drag on the floor or on a surface for the footprint.\n2. Release and move the mouse up or down for "
         "the height.\n3. Click to finish. Esc or right-click cancels."
      );
      ImGui::TextDisabled("Snapping to the grid: %s (Ctrl inverts)", context.settings.snap_enabled ? "on" : "off");
   }

private:
   enum class Phase
   {
      Idle,
      Footprint,
      Height,
   };

   void start(EditorContext& context, const ViewportInput& input, const NodeType& type)
   {
      // On a surface the new shape stands on the height of the point under the cursor, otherwise on the floor.
      const std::optional<glm::vec3> surface = input.surface_at ? input.surface_at(input.mouse) : std::nullopt;
      const float base = surface.has_value() ? surface->z : 0.0f;
      const std::optional<glm::vec3> point = surface.has_value() ? surface : hitPlane(input, base);
      if (!point.has_value())
      {
         return;
      }
      _start = snapped(context, input, *point);
      _start.z = base;
      _current = _start;
      _height = 0.0f;
      _object_id = modelingtools::createObject(context, type, context.create_mode, _start);
      if (_object_id == 0)
      {
         return;
      }
      _phase = Phase::Footprint;
      context.tool_busy = true;
   }

   void finish(EditorContext& context)
   {
      _phase = Phase::Idle;
      _object_id = 0;
      context.tool_busy = false;
   }

   float radius() const
   {
      return glm::length(glm::vec2(_current - _start));
   }

   /// \brief height of the point on the vertical line through the footprint that is closest to the mouse ray.
   float heightUnderRay(const ViewportInput& input) const
   {
      const glm::vec3 axis_point = footprintCenter();
      const glm::vec3 axis{0.0f, 0.0f, 1.0f};
      const glm::vec3 offset = axis_point - input.ray_origin;
      const float along = glm::dot(input.ray_direction, axis);
      const float denominator = 1.0f - along * along;
      if (denominator < parallel_epsilon)
      {
         return _height;
      }
      const float t = (glm::dot(offset, input.ray_direction) * along - glm::dot(offset, axis)) / denominator;
      return t;
   }

   glm::vec3 footprintCenter() const
   {
      const NodeType* type = _type;
      return ((type != nullptr) && isRadial(*type)) ? _start : (_start + _current) * 0.5f;
   }

   void apply(EditorContext& context, const NodeType& type)
   {
      _type = &type;
      SceneObject* object = context.document.scene().find(_object_id);
      if (object == nullptr)
      {
         return;
      }
      DragSizes sizes;
      const glm::vec2 footprint = glm::abs(glm::vec2(_current - _start));
      sizes.width = std::max(footprint.x, min_drag_mm);
      sizes.depth = std::max(footprint.y, min_drag_mm);
      sizes.radius = std::max(radius(), min_drag_mm);
      if (_phase == Phase::Height)
      {
         sizes.height = _height;
      }
      float height = applySizes(object->shape, type, sizes);
      if (type.kind == NodeKind::Profile)
      {
         // A profile's height belongs to its lift modifier (Extrude), which is the first entry of the new stack.
         for (NodeInstance& modifier : object->modifiers)
         {
            const NodeType* lift = context.library.find(modifier.type_id);
            if ((lift != nullptr) && lift->isLift())
            {
               height = applySizes(modifier, *lift, DragSizes{.height = sizes.height.value_or(0.0f)});
               if (!sizes.height.has_value())
               {
                  height = 0.0f;
               }
            }
         }
      }
      // Shapes are centred on their origin, so the centre goes half the height above the plane to stand on it.
      glm::vec3 position = footprintCenter();
      position.z = _start.z + height * 0.5f;
      glm::mat4 world = scenecommands::parentWorldMatrix(context.document.scene(), _object_id);
      object->transform.position = glm::vec3(glm::inverse(world) * glm::vec4(position, 1.0f));
      context.document.touch();
   }

   Phase _phase = Phase::Idle;
   int _object_id = 0;
   const NodeType* _type = nullptr;
   glm::vec3 _start{0.0f};
   glm::vec3 _current{0.0f};
   float _height = 0.0f;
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
            draw.AddCircleFilled(*at, theme::px(marker_radius), theme::color(theme::accent));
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
      draw.AddLine(*from, *to, theme::color(theme::accent), theme::px(line_thickness));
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
glm::vec3 restingPosition(const NodeType& type, const glm::vec3& point)
{
   const NodeInstance defaults = NodeInstance::fromType(type);
   float height = 0.0f;
   if (const int tall = findLength(type, height_names, ParameterType::Float); tall >= 0)
   {
      height = defaults.values[static_cast<std::size_t>(tall)].x;
   }
   else if (const int box = findLength(type, width_names, ParameterType::Vec3); box >= 0)
   {
      height = defaults.values[static_cast<std::size_t>(box)].z;
   }
   else if (const int radii = type.parameterIndex("radii"); radii >= 0)
   {
      height = 2.0f * defaults.values[static_cast<std::size_t>(radii)].z;
   }
   else if (const int radius = findLength(type, radius_names, ParameterType::Float); radius >= 0)
   {
      height = 2.0f * defaults.values[static_cast<std::size_t>(radius)].x;
   }
   return point + glm::vec3(0.0f, 0.0f, height * 0.5f);
}

int createObject(EditorContext& context, const NodeType& type, BooleanMode mode, const glm::vec3& world_position)
{
   const int id = scenecommands::createShape(context.document, context.library, type, mode, world_position);
   SceneObject* object = context.document.scene().find(id);
   if ((object == nullptr) || (type.kind != NodeKind::Profile))
   {
      return id;
   }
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
}  // namespace modelingtools

void registerModelingExtensions(EditorExtensions& extensions)
{
   auto create = std::make_shared<CreateTool>();
   ViewportToolExtension create_tool;
   create_tool.id = modelingtools::create_tool_id;
   create_tool.name = "Place by dragging";
   create_tool.icon = ICON_FA_PEN_RULER;
   create_tool.tooltip = "Drag on the floor or a surface to place the shape chosen in the Create panel";
   // The Create panel starts this tool; a toolbar button without a chosen shape would do nothing.
   create_tool.show_in_toolbar = false;
   create_tool.update = [create](EditorContext& context, const ViewportInput& input) { return create->update(context, input); };
   create_tool.draw_overlay = [create](EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   { create->drawOverlay(context, input, draw); };
   create_tool.draw_options = [create](EditorContext& context) { create->drawOptions(context); };
   extensions.addViewportTool(std::move(create_tool));

   auto measure = std::make_shared<MeasureTool>();
   ViewportToolExtension measure_tool;
   measure_tool.id = modelingtools::measure_tool_id;
   measure_tool.name = "Measure";
   measure_tool.icon = ICON_FA_RULER;
   measure_tool.shortcut = "M";
   measure_tool.tooltip = "Click two points to see the distance and the offset along X, Y and Z";
   measure_tool.update = [measure](EditorContext& context, const ViewportInput& input) { return measure->update(context, input); };
   measure_tool.draw_overlay = [measure](EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   { measure->drawOverlay(context, input, draw); };
   measure_tool.draw_options = [measure](EditorContext& context) { measure->drawOptions(context); };
   extensions.addViewportTool(std::move(measure_tool));
}
