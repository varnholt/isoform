// The voxel module: Convert to sculpt, and the sculpt tool with its brushes (see core/sculpt.h).
#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <glm/geometric.hpp>
#include <glm/mat3x3.hpp>
#include <glm/matrix.hpp>
#include <memory>
#include <optional>
#include <string>

#include "core/sculpt.h"
#include "core/sculptlayers.h"
#include "core/sculptmask.h"
#include "core/sculptpaint.h"
#include "core/units.h"
#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "gpu/sculptbake.h"
#include "gpu/volumetextures.h"

namespace
{
constexpr float min_radius_px = 2.0f;
constexpr float max_radius_px = 400.0f;
constexpr float min_radius_mm = 0.05f;
constexpr float max_radius_mm = 500.0f;
constexpr float radius_key_factor = 1.15f;  // [ and ] change the brush size by this factor
constexpr int cursor_segments = 48;
constexpr float cursor_thickness = 2.0f;
constexpr float normal_line_share = 0.5f;  // the cursor's normal line is this share of the radius long
// a surface point under the mouse belongs to the sculpt object when the object's own distance there is this small,
// in cells; points on other objects are ignored
constexpr float surface_tolerance_cells = 3.0f;
constexpr float parallel_epsilon = 1e-5f;

/// \brief returns how far the object's space is scaled in the world, on average.
float worldScale(const glm::mat4& world)
{
   const glm::mat3 linear(world);
   return (glm::length(linear[0]) + glm::length(linear[1]) + glm::length(linear[2])) / 3.0f;
}

/// \brief returns the world length that covers this many viewport pixels at a world point.
float worldLengthOfPixels(const ViewportInput& input, const glm::vec3& point, float pixels)
{
   const glm::vec4 clip = input.view_projection * glm::vec4(point, 1.0f);
   if (clip.w <= 0.0f)
   {
      return 0.0f;
   }
   const glm::vec3 ndc = glm::vec3(clip) / clip.w;
   const glm::vec3 shifted = ndc + glm::vec3(2.0f * pixels / std::max(input.viewport_size.x, 1.0f), 0.0f, 0.0f);
   const glm::vec4 back = glm::inverse(input.view_projection) * glm::vec4(shifted, 1.0f);
   return glm::length(glm::vec3(back) / back.w - point);
}

std::optional<ImVec2> toScreen(const ViewportInput& input, const glm::vec3& point)
{
   const auto at = input.toScreen(point);
   return at ? std::optional<ImVec2>(ImVec2{at->x, at->y}) : std::nullopt;
}

const char* brushTooltip(sculpt::Brush brush)
{
   switch (brush)
   {
      case sculpt::Brush::Standard:
         return "Raises the surface along the stroke; Alt digs in";
      case sculpt::Brush::ClayBuildup:
         return "Builds up flat layers like strips of clay; Alt scrapes them off";
      case sculpt::Brush::Inflate:
         return "Swells the surface outward along its own directions; Alt shrinks it";
      case sculpt::Brush::Smooth:
         return "Evens out bumps and dents (also Shift with any brush)";
      case sculpt::Brush::Move:
         return "Grabs the surface under the brush and drags it with the mouse";
      case sculpt::Brush::Flatten:
         return "Presses the surface onto a flat plane";
      case sculpt::Brush::Pinch:
         return "Pulls the surface towards the stroke, sharpening ridges and creases; Alt spreads it";
      case sculpt::Brush::DamStandard:
         return "Cuts a sharp crease along the stroke; Alt raises a sharp ridge";
   }
   return "";
}

/// \brief the sculpt tool: brushes on the selected sculpt object.
class SculptTool
{
public:
   bool update(EditorContext& context, const ViewportInput& input)
   {
      const bool cancel = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (input.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right));
      if (cancel)
      {
         if (_mask_stroke || _paint_stroke)
         {
            _mask_stroke.reset();
            _paint_stroke.reset();
            context.tool_busy = false;
         }
         finishStroke(context);
         _cursor.reset();
         return false;
      }
      Scene& scene = context.document.scene();
      SceneObject* target = scene.find(context.document.primary());
      if ((target == nullptr) || (target->kind != SceneObject::Kind::Volume) || !target->volume)
      {
         finishStroke(context);
         _cursor.reset();
         if (input.hovered)
         {
            context.hint = "Sculpt: select a sculpt object, or turn the selected part into one with Convert to sculpt in the Modify panel";
         }
         return true;
      }
      if (_stroke && (_stroke_object != target->id))
      {
         finishStroke(context);
      }
      if (input.hovered && !ImGui::GetIO().WantTextInput)
      {
         if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket))
         {
            scaleRadius(1.0f / radius_key_factor);
         }
         if (ImGui::IsKeyPressed(ImGuiKey_RightBracket))
         {
            scaleRadius(radius_key_factor);
         }
      }

      const glm::mat4 world = scene.worldMatrix(target->id);
      const glm::mat4 to_object = glm::inverse(world);
      const float scale = worldScale(world);
      const VoxelVolume& volume = *target->volume;
      updateCursor(input, world, to_object, scale, volume);

      _view_direction = input.ray_direction;
      if (input.left_clicked && _cursor && !_stroke && !_mask_stroke && !_paint_stroke)
      {
         if ((_mode == DragMode::Mask) || input.ctrl)
         {
            startMaskStroke(context, input, *target, scale);
         }
         else if (_mode == DragMode::Paint)
         {
            startPaintStroke(context, input, *target, scale);
         }
         else
         {
            startStroke(context, input, *target, scale);
         }
      }
      if (_mask_stroke || _paint_stroke)
      {
         if (input.left_down && _cursor)
         {
            if (_mask_stroke)
            {
               _mask_stroke->moveTo(target->sculpt_mask, _cursor->local);
            }
            else
            {
               _paint_stroke->moveTo(target->sculpt_paint, _cursor->local, target->sculpt_mask);
            }
            context.document.touch();
         }
         if (!input.left_down)
         {
            _mask_stroke.reset();
            _paint_stroke.reset();
            context.tool_busy = false;
         }
      }
      if (_stroke && input.left_down)
      {
         continueStroke(context, input, *target, to_object);
      }
      if (_stroke && !input.left_down)
      {
         finishStroke(context);
      }
      if (input.hovered)
      {
         context.hint = std::string("Sculpt (") + sculpt::brushName(_settings.brush) +
                        "): drag on the surface | Alt: subtract or erase | Shift: smooth | Ctrl: paint mask | [ ]: brush size | Esc or "
                        "right-click: stop";
      }
      return true;
   }

   void drawOverlay(EditorContext&, const ViewportInput& input, ImDrawList& draw) const
   {
      if (!_cursor || !input.hovered)
      {
         return;
      }
      const glm::vec3 normal = _cursor->normal;
      const glm::vec3 helper = (std::abs(normal.z) < 0.9f) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
      const glm::vec3 u = glm::normalize(glm::cross(normal, helper));
      const glm::vec3 v = glm::cross(normal, u);
      const bool subtract = _settings.invert != ImGui::GetIO().KeyAlt;
      const bool smooth = ImGui::GetIO().KeyShift || (_settings.brush == sculpt::Brush::Smooth);
      const bool masking = (_mode == DragMode::Mask) || ImGui::GetIO().KeyCtrl;
      ImU32 color = theme::color(
         masking ? theme::colors().text : (smooth ? theme::colors().success : (subtract ? theme::colors().danger : theme::colors().accent))
      );
      if (!masking && (_mode == DragMode::Paint))
      {
         color = ImGui::ColorConvertFloat4ToU32({_paint_color.r, _paint_color.g, _paint_color.b, 1.0f});
      }
      ImVec2 points[cursor_segments];
      int count = 0;
      for (int i = 0; i < cursor_segments; ++i)
      {
         const float angle = 2.0f * 3.14159265f * static_cast<float>(i) / cursor_segments;
         const glm::vec3 point = _cursor->position + (u * std::cos(angle) + v * std::sin(angle)) * _cursor->radius;
         if (const auto at = toScreen(input, point))
         {
            points[count++] = *at;
         }
      }
      if (count == cursor_segments)
      {
         draw.AddPolyline(points, count, color, ImDrawFlags_Closed, theme::px(cursor_thickness));
      }
      const auto from = toScreen(input, _cursor->position);
      const auto to = toScreen(input, _cursor->position + normal * (_cursor->radius * normal_line_share));
      if (from && to)
      {
         draw.AddLine(*from, *to, color, theme::px(cursor_thickness));
      }
   }

   void drawOptions(EditorContext& context)
   {
      Scene& scene = context.document.scene();
      SceneObject* selected = scene.find(context.document.primary());
      const bool is_sculpt = (selected != nullptr) && (selected->kind == SceneObject::Kind::Volume);
      if (!is_sculpt)
      {
         drawConvert(context, selected);
         return;
      }
      drawDragMode();
      drawBrushes();
      drawBrushSettings(context);
      drawMask(context, *selected);
      drawPaint(context, *selected);
      drawLayers(context, *selected);
      if (!_report.empty())
      {
         ImGui::Spacing();
         ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
         ImGui::TextWrapped("%s", _report.c_str());
         ImGui::PopStyleColor();
      }
   }

   /// \brief Convert to sculpt for the menu, the toolbar and the options.
   void convert(EditorContext& context)
   {
      const int id = context.document.primary();
      const SceneObject* object = context.document.scene().find(id);
      if ((object == nullptr) || (context.sampler == nullptr))
      {
         return;
      }
      if (object->kind == SceneObject::Kind::Volume)
      {
         context.active_tool = sculpt_tool_id;
         return;
      }
      std::string error;
      const auto start = std::chrono::steady_clock::now();
      if (!convertToSculpt(*context.sampler, context.document.scene(), context.library, id, _auto_detail ? 0.0f : _detail_mm, error))
      {
         context.log.add(LogWindow::Level::Error, "Convert to sculpt: " + error);
         return;
      }
      context.document.touch();
      const SceneObject* converted = context.document.scene().find(id);
      const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
      const glm::ivec3 size = converted->volume->size;
      char text[200];
      std::snprintf(
         text,
         sizeof(text),
         "Converted \"%s\" to a sculpt: %d x %d x %d samples, %s apart, in %.0f ms",
         converted->name.c_str(),
         size.x,
         size.y,
         size.z,
         formatLength(converted->volume->cell_size, context.settings.display_unit).c_str(),
         ms
      );
      context.log.add(LogWindow::Level::Info, text);
      context.active_tool = sculpt_tool_id;
   }

   static bool canConvert(const EditorContext& context)
   {
      const SceneObject* object = context.document.scene().find(context.document.primary());
      return (object != nullptr) && (object->kind != SceneObject::Kind::Light) && (object->kind != SceneObject::Kind::Volume);
   }

private:
   struct Cursor
   {
      glm::vec3 position{0.0f};  //!< world
      glm::vec3 normal{0.0f, 0.0f, 1.0f};
      glm::vec3 local{0.0f};  //!< object space
      float radius = 1.0f;    //!< world millimetres
   };

   void scaleRadius(float factor)
   {
      if (_radius_on_screen)
      {
         _radius_px = std::clamp(_radius_px * factor, min_radius_px, max_radius_px);
      }
      else
      {
         _settings.radius_mm = std::clamp(_settings.radius_mm * factor, min_radius_mm, max_radius_mm);
      }
   }

   void updateCursor(const ViewportInput& input, const glm::mat4& world, const glm::mat4& to_object, float scale, const VoxelVolume& volume)
   {
      // while a stroke runs the cursor follows the stroke, even where the picture lags a frame behind
      std::optional<glm::vec3> hit;
      if (input.hovered && input.surface_at)
      {
         hit = input.surface_at(input.mouse);
      }
      if (!hit)
      {
         if (!_stroke)
         {
            _cursor.reset();
         }
         return;
      }
      const glm::vec3 local = glm::vec3(to_object * glm::vec4(*hit, 1.0f));
      if (std::abs(volume.sample(local)) > surface_tolerance_cells * volume.cell_size + 0.1f * _settings.radius_mm)
      {
         if (!_stroke)
         {
            _cursor.reset();
         }
         return;
      }
      Cursor cursor;
      cursor.position = *hit;
      cursor.local = local;
      cursor.radius = _radius_on_screen ? worldLengthOfPixels(input, *hit, _radius_px) : _settings.radius_mm;
      const glm::vec3 local_normal = sculpt::areaNormal(volume, local, cursor.radius / scale);
      cursor.normal = glm::normalize(glm::transpose(glm::inverse(glm::mat3(world))) * local_normal);
      _cursor = cursor;
   }

   void startStroke(EditorContext& context, const ViewportInput& input, SceneObject& target, float scale)
   {
      sculpt::BrushSettings settings = _settings;
      settings.radius_mm = _cursor->radius / scale;
      settings.invert = _settings.invert != input.alt;
      if (input.shift)
      {
         settings.brush = sculpt::Brush::Smooth;
         settings.invert = false;
      }
      sculptlayers::prepareStroke(target.sculpt_layers, target.volume);
      _stroke_before = target.volume;
      _stroke.emplace(target.volume, settings, target.sculpt_mask);
      _stroke_object = target.id;
      _grab_world = _cursor->position;
      _drag_plane_normal = input.ray_direction;
      _frames = 0;
      _total_ms = 0.0;
      _slowest_ms = 0.0;
      context.tool_busy = true;
      apply(context, target, [&] { _stroke->moveTo(_cursor->local); });
   }

   void startMaskStroke(EditorContext& context, const ViewportInput& input, SceneObject& target, float scale)
   {
      sculpt::BrushSettings settings = _settings;
      settings.radius_mm = _cursor->radius / scale;
      settings.invert = input.alt;  // Alt erases the mask
      if (!target.sculpt_mask.matches(*target.volume))
      {
         target.sculpt_mask = SparseGrid<std::uint8_t>::matching(*target.volume);
      }
      _mask_stroke.emplace(target.volume, settings);
      context.tool_busy = true;
   }

   void startPaintStroke(EditorContext& context, const ViewportInput& input, SceneObject& target, float scale)
   {
      sculpt::BrushSettings settings = _settings;
      settings.radius_mm = _cursor->radius / scale;
      settings.invert = input.alt;  // Alt wipes the paint off
      _paint_stroke.emplace(target.volume, settings, _paint_color);
      context.tool_busy = true;
   }

   void continueStroke(EditorContext& context, const ViewportInput& input, SceneObject& target, const glm::mat4& to_object)
   {
      if (_stroke->settings().brush == sculpt::Brush::Move)
      {
         // the grabbed point follows the mouse on the plane facing the camera through it
         const float facing = glm::dot(input.ray_direction, _drag_plane_normal);
         if (std::abs(facing) < parallel_epsilon)
         {
            return;
         }
         const float t = glm::dot(_grab_world - input.ray_origin, _drag_plane_normal) / facing;
         const glm::vec3 offset = input.ray_origin + input.ray_direction * t - _grab_world;
         if (glm::length(offset) == _last_drag)
         {
            return;
         }
         _last_drag = glm::length(offset);
         apply(context, target, [&] { _stroke->drag(glm::mat3(to_object) * offset); });
         return;
      }
      if (_cursor)
      {
         apply(context, target, [&] { _stroke->moveTo(_cursor->local); });
      }
   }

   template <typename Step>
   void apply(EditorContext& context, SceneObject& target, const Step& step)
   {
      const int before = _stroke->dabCount();
      const auto start = std::chrono::steady_clock::now();
      step();
      if (_stroke->dabCount() == before)
      {
         return;
      }
      const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
      ++_frames;
      _total_ms += ms;
      _slowest_ms = std::max(_slowest_ms, ms);
      target.volume = _stroke->volume();
      context.document.touch();
   }

   void finishStroke(EditorContext& context)
   {
      if (!_stroke)
      {
         return;
      }
      // the stroke goes into the active layer; skipped when the object no longer shows the stroke (undone meanwhile)
      SceneObject* target = context.document.scene().find(_stroke_object);
      if ((target != nullptr) && (target->volume == _stroke->volume()) && (_stroke_before != _stroke->volume()))
      {
         _stroke->finish();
         sculpt::commitStroke(*target, *_stroke_before, _stroke->volume());
      }
      _stroke_before.reset();
      if (_frames > 0)
      {
         char text[160];
         std::snprintf(
            text,
            sizeof(text),
            "Last stroke: %d dabs; brush work %.1f ms per frame on average, %.1f ms at most",
            _stroke->dabCount(),
            _total_ms / _frames,
            _slowest_ms
         );
         _report = text;
      }
      _stroke.reset();
      _stroke_object = -1;
      _last_drag = -1.0f;
      context.tool_busy = false;
   }

   void drawDragMode()
   {
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Drag");
      ImGui::SameLine();
      int mode = static_cast<int>(_mode);
      ImGui::RadioButton("Sculpt", &mode, static_cast<int>(DragMode::Sculpt));
      widgets::tooltip("Dragging shapes the surface with the brush");
      ImGui::SameLine();
      ImGui::RadioButton("Mask", &mode, static_cast<int>(DragMode::Mask));
      widgets::tooltip(
         "Dragging paints a mask (also Ctrl in any mode); Alt erases it. Masked parts show dark blue and the "
         "brushes and paint leave them alone"
      );
      ImGui::SameLine();
      ImGui::RadioButton("Paint", &mode, static_cast<int>(DragMode::Paint));
      widgets::tooltip("Dragging paints colour onto the surface; Alt wipes it off");
      _mode = static_cast<DragMode>(mode);
   }

   void drawPaint(EditorContext& context, SceneObject& object)
   {
      widgets::sectionHeading("Paint");
      widgets::rowLabel("Colour");
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::ColorEdit3("##paint_color", &_paint_color.r, ImGuiColorEditFlags_Float);
      widgets::tooltip(
         "The colour the Paint mode puts on, in the same values as a material colour; it replaces the material's colour where it covers"
      );
      const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
      if (ImGui::Button("Fill", {half, 0}))
      {
         object.sculpt_paint = sculptpaint::filled(object.sculpt_paint, *object.volume, _paint_color, object.sculpt_mask);
         context.document.touch();
      }
      widgets::tooltip("Paints the whole surface with the colour, except where masked");
      ImGui::SameLine();
      ImGui::BeginDisabled(object.sculpt_paint.empty());
      if (ImGui::Button("Clear paint", {half, 0}))
      {
         object.sculpt_paint = {};
         context.document.touch();
      }
      ImGui::EndDisabled();
      widgets::tooltip("Removes all paint: the material's colour shows again");
   }

   void drawMask(EditorContext& context, SceneObject& object)
   {
      widgets::sectionHeading("Mask");
      ImGui::TextDisabled("Drag with Mask on (or Ctrl) to paint it; Alt erases.");
      const auto replace = [&](SparseGrid<std::uint8_t> mask)
      {
         object.sculpt_mask = std::move(mask);
         context.document.touch();
      };
      const VoxelVolume& volume = *object.volume;
      const bool has_mask = object.sculpt_mask.matches(volume) && !object.sculpt_mask.empty();
      const float third = (ImGui::GetContentRegionAvail().x - 2.0f * ImGui::GetStyle().ItemSpacing.x) / 3.0f;
      if (ImGui::Button("Invert", {third, 0}))
      {
         replace(sculptmask::inverted(object.sculpt_mask, volume));
      }
      widgets::tooltip("Protected parts become free and free parts protected");
      ImGui::SameLine();
      ImGui::BeginDisabled(!has_mask);
      if (ImGui::Button("Blur", {third, 0}))
      {
         replace(sculptmask::blurred(object.sculpt_mask, volume));
      }
      widgets::tooltip("Softens the mask's edges, so brushes fade in instead of stopping at a line");
      ImGui::SameLine();
      if (ImGui::Button("Clear", {third, 0}))
      {
         replace({});
      }
      widgets::tooltip("Removes the mask: the brushes reach everything again");
      ImGui::EndDisabled();
      if (ImGui::Button("Cavity", {third, 0}))
      {
         replace(sculptmask::fromCavity(volume));
      }
      widgets::tooltip("Masks the hollows: creases, dents and the space between bumps");
      ImGui::SameLine();
      if (ImGui::Button("Edges", {third, 0}))
      {
         replace(sculptmask::fromEdges(volume));
      }
      widgets::tooltip("Masks sharp creases and ridges");
      ImGui::SameLine();
      if (ImGui::Button("Facing view", {third, 0}))
      {
         // a direction in the world becomes M^-1 d in the object, so that it keeps its angle to the surface normals
         const glm::mat3 to_object(glm::inverse(context.document.scene().worldMatrix(object.id)));
         replace(sculptmask::fromFacing(volume, to_object * -_view_direction));
      }
      widgets::tooltip("Masks the surface that faces you in the viewport");
   }

   void drawLayers(EditorContext& context, SceneObject& object)
   {
      widgets::sectionHeading("Layers");
      SculptLayers& layers = object.sculpt_layers;
      const float strength_width = ImGui::GetFontSize() * 4.5f;
      const float eye_width = ImGui::GetFrameHeight();
      if (ImGui::Selectable("Base", layers.active < 0))
      {
         layers.active = -1;
      }
      widgets::tooltip("Strokes go into the sculpt itself, under every layer");
      // top layer first, as in ZBrush and image editors
      for (int i = static_cast<int>(layers.layers.size()) - 1; i >= 0; --i)
      {
         SculptLayer& layer = layers.layers[static_cast<std::size_t>(i)];
         ImGui::PushID(i);
         if (ImGui::Button(layer.visible ? ICON_FA_EYE : ICON_FA_EYE_SLASH, {eye_width, 0}))
         {
            sculptlayers::setVisible(layers, object.volume, i, !layer.visible);
            context.document.touch();
         }
         widgets::tooltip("Show or hide what this layer changed");
         ImGui::SameLine();
         const float name_width = ImGui::GetContentRegionAvail().x - strength_width - ImGui::GetStyle().ItemSpacing.x;
         if (_renaming == i)
         {
            ImGui::SetNextItemWidth(name_width);
            if (!ImGui::IsAnyItemActive())
            {
               ImGui::SetKeyboardFocusHere();
            }
            if (ImGui::InputText("##name", _rename_text, sizeof(_rename_text), ImGuiInputTextFlags_EnterReturnsTrue) ||
                ImGui::IsItemDeactivated())
            {
               if (_rename_text[0] != '\0')
               {
                  layer.name = _rename_text;
                  context.document.touch();
               }
               _renaming = -1;
            }
         }
         else
         {
            if (ImGui::Selectable(layer.name.c_str(), layers.active == i, ImGuiSelectableFlags_AllowDoubleClick, {name_width, 0}))
            {
               layers.active = i;
               if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
               {
                  _renaming = i;
                  std::snprintf(_rename_text, sizeof(_rename_text), "%s", layer.name.c_str());
               }
            }
            widgets::tooltip("Strokes go into the selected layer; it shows at strength 1 while you sculpt on it. Double-click to rename");
         }
         ImGui::SameLine();
         ImGui::SetNextItemWidth(strength_width);
         float strength = layer.strength;
         widgets::NumberSpec spec{"%.2f", nullptr, 0.005f, 0.05f, min_layer_strength, max_layer_strength, true};
         if (widgets::numberValue("##strength", &strength, 1, spec))
         {
            sculptlayers::setStrength(layers, object.volume, i, strength);
            context.document.touch();
         }
         widgets::tooltip("How strongly the layer shows: 0 leaves it out, 1 as sculpted, 2 doubles it, below 0 turns it over");
         ImGui::PopID();
      }
      const float width = (ImGui::GetContentRegionAvail().x - 2.0f * ImGui::GetStyle().ItemSpacing.x) / 3.0f;
      if (ImGui::Button(ICON_FA_PLUS " Add", {width, 0}))
      {
         sculptlayers::add(layers, object.volume, "Layer " + std::to_string(layers.layers.size() + 1));
         context.document.touch();
      }
      widgets::tooltip("Adds an empty layer on top; the next strokes go into it");
      ImGui::SameLine();
      ImGui::BeginDisabled(layers.active < 0);
      if (ImGui::Button("Merge", {width, 0}))
      {
         sculptlayers::merge(layers, object.volume, layers.active);
         context.document.touch();
      }
      widgets::tooltip("Moves the selected layer into the base as it shows now, at its strength");
      ImGui::SameLine();
      if (ImGui::Button(ICON_FA_TRASH " Delete", {width, 0}))
      {
         sculptlayers::remove(layers, object.volume, layers.active);
         context.document.touch();
      }
      widgets::tooltip("Removes the selected layer and everything its strokes changed");
      ImGui::EndDisabled();
   }

   void drawConvert(EditorContext& context, const SceneObject* selected)
   {
      ImGui::TextWrapped(
         "Sculpting works on sculpt objects: a part or group sampled into a grid of distances. Select a part or group and "
         "convert it; it keeps its place, position and material."
      );
      ImGui::Checkbox("Automatic detail", &_auto_detail);
      widgets::tooltip("Picks the grid spacing from the object's size, about 200 samples along its longest side");
      if (!_auto_detail)
      {
         widgets::rowLabel("Detail");
         widgets::lengthValue("##detail", &_detail_mm, 1, context.settings.display_unit, 0.01f, 100.0f);
         widgets::tooltip("Distance between grid points: smaller keeps finer detail but needs more memory and slower strokes");
      }
      ImGui::BeginDisabled(!canConvert(context));
      if (ImGui::Button(ICON_FA_CUBES_STACKED "  Convert to sculpt", {-FLT_MIN, 0}))
      {
         convert(context);
      }
      ImGui::EndDisabled();
      if (selected == nullptr)
      {
         ImGui::TextDisabled("Nothing selected.");
      }
   }

   void drawBrushes()
   {
      widgets::sectionHeading("Brush");
      const float width = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
      for (int i = 0; i < sculpt::brush_count; ++i)
      {
         const auto brush = static_cast<sculpt::Brush>(i);
         const bool active = (_settings.brush == brush);
         if (active)
         {
            ImGui::PushStyleColor(ImGuiCol_Button, theme::colors().accent_soft);
            ImGui::PushStyleColor(ImGuiCol_Border, theme::colors().accent);
         }
         if (ImGui::Button(sculpt::brushName(brush), {width, 0}))
         {
            _settings.brush = brush;
         }
         if (active)
         {
            ImGui::PopStyleColor(2);
         }
         widgets::tooltip(brushTooltip(brush));
         if ((i % 2) == 0)
         {
            ImGui::SameLine();
         }
      }
   }

   void drawBrushSettings(EditorContext& context)
   {
      widgets::sectionHeading("Settings");
      widgets::rowLabel("Size on");
      int mode = _radius_on_screen ? 0 : 1;
      ImGui::RadioButton("Screen", &mode, 0);
      widgets::tooltip("The brush keeps its size on the screen while you zoom");
      ImGui::SameLine();
      ImGui::RadioButton("Model", &mode, 1);
      widgets::tooltip("The brush keeps its size on the model, in millimetres");
      _radius_on_screen = (mode == 0);

      widgets::rowLabel("Radius");
      if (_radius_on_screen)
      {
         widgets::NumberSpec spec{"%.0f px", nullptr, 0.5f, 5.0f, min_radius_px, max_radius_px, true};
         widgets::numberValue("##radius_px", &_radius_px, 1, spec);
      }
      else
      {
         widgets::lengthValue("##radius_mm", &_settings.radius_mm, 1, context.settings.display_unit, min_radius_mm, max_radius_mm);
      }
      widgets::tooltip("Brush radius; [ and ] change it while sculpting");

      widgets::rowLabel("Strength");
      widgets::NumberSpec strength{"%.2f", nullptr, 0.005f, 0.05f, 0.0f, 1.0f, true};
      widgets::numberValue("##strength", &_settings.strength, 1, strength);
      widgets::tooltip("How much each dab of the brush changes the surface");

      widgets::rowLabel("Falloff");
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (ImGui::BeginCombo("##falloff", sculpt::falloffName(_settings.falloff)))
      {
         for (int i = 0; i < sculpt::falloff_count; ++i)
         {
            const auto falloff = static_cast<sculpt::Falloff>(i);
            if (ImGui::Selectable(sculpt::falloffName(falloff), _settings.falloff == falloff))
            {
               _settings.falloff = falloff;
            }
         }
         ImGui::EndCombo();
      }
      widgets::tooltip("How the effect fades from the brush centre to its edge");

      widgets::rowLabel("Subtract");
      ImGui::Checkbox("##subtract", &_settings.invert);
      widgets::tooltip("Dig in instead of building up; holding Alt while sculpting flips this");

      widgets::rowLabel("Symmetry");
      const char* const axes[] = {"X", "Y", "Z"};
      for (int axis = 0; axis < 3; ++axis)
      {
         if (axis > 0)
         {
            ImGui::SameLine();
         }
         bool on = _settings.symmetry[axis];
         if (ImGui::Checkbox(axes[axis], &on))
         {
            _settings.symmetry[axis] = on;
         }
         widgets::tooltip("Mirror every dab across the object's own plane through its centre, along this axis");
      }
      ImGui::Spacing();
      ImGui::TextDisabled("Shift while sculpting smooths with any brush.");
   }

   sculpt::BrushSettings _settings;
   bool _radius_on_screen = true;
   float _radius_px = 40.0f;
   bool _auto_detail = true;
   float _detail_mm = 0.5f;
   std::optional<Cursor> _cursor;
   std::optional<sculpt::Stroke> _stroke;
   enum class DragMode
   {
      Sculpt,
      Mask,
      Paint,
   };
   std::optional<sculptmask::MaskStroke> _mask_stroke;
   std::optional<sculptpaint::PaintStroke> _paint_stroke;
   DragMode _mode = DragMode::Sculpt;
   glm::vec3 _paint_color{0.8f, 0.25f, 0.2f};
   glm::vec3 _view_direction{0.0f, 1.0f, 0.0f};  //!< where the camera looked last, in the world
   std::shared_ptr<const VoxelVolume> _stroke_before;
   int _renaming = -1;          //!< the layer whose name is being edited
   char _rename_text[64] = {};  //!< the volume the stroke started from, to file it under its layer
   int _stroke_object = -1;
   glm::vec3 _grab_world{0.0f};
   glm::vec3 _drag_plane_normal{0.0f, 0.0f, 1.0f};
   float _last_drag = -1.0f;
   int _frames = 0;
   double _total_ms = 0.0;
   double _slowest_ms = 0.0;
   std::string _report;
};
}  // namespace

void registerVoxelExtensions(EditorExtensions& extensions)
{
   auto tool = std::make_shared<SculptTool>();
   VolumeTextures::shared().setShowMasks(true);  // the editor shows masks darker; renders for files do not

   MenuItemExtension convert;
   convert.menu_path = "Edit/Convert to sculpt";
   convert.icon = ICON_FA_CUBES_STACKED;
   convert.tooltip = "Turns the selected part or group into a sculpt object that the Sculpt brushes can shape";
   convert.show_in_toolbar = true;
   convert.run = [tool](EditorContext& context) { tool->convert(context); };
   convert.is_enabled = [](const EditorContext& context) { return SculptTool::canConvert(context); };
   extensions.addMenuItem(std::move(convert));

   ViewportToolExtension sculpt_tool;
   sculpt_tool.id = sculpt_tool_id;
   sculpt_tool.name = "Sculpt";
   sculpt_tool.icon = ICON_FA_HAND_DOTS;
   sculpt_tool.shortcut = "C";
   sculpt_tool.tooltip = "Shape a sculpt object with brushes: Standard, Clay Buildup, Inflate, Smooth, Move, Flatten, Pinch, Dam Standard";
   sculpt_tool.update = [tool](EditorContext& context, const ViewportInput& input) { return tool->update(context, input); };
   sculpt_tool.draw_overlay = [tool](EditorContext& context, const ViewportInput& input, ImDrawList& draw)
   { tool->drawOverlay(context, input, draw); };
   sculpt_tool.draw_options = [tool](EditorContext& context) { tool->drawOptions(context); };
   extensions.addViewportTool(std::move(sculpt_tool));
}
