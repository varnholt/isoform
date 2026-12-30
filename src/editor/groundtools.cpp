#include "editor/groundtools.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/widgets.h"
#include "gpu/placement.h"

namespace
{
/// the selected shapes and groups, without what sits inside another selected group
std::vector<int> selectedObjects(const EditorContext& context)
{
   std::vector<int> ids = scenecommands::topLevelSelection(context.document);
   std::erase_if(
      ids,
      [&](int id)
      {
         const SceneObject* object = context.document.scene().find(id);
         return (object == nullptr) || (id == 0) || !hasVisibleGeometry(*object);
      }
   );
   return ids;
}

ObjectBoundsMap measuredBoxes(const EditorContext& context)
{
   return (context.scene_bounds != nullptr) ? context.scene_bounds->currentBounds(context.document.scene(), context.library)
                                            : ObjectBoundsMap{};
}

constexpr int most_field_copies = 100000;

class ScatterTool
{
public:
   bool update(EditorContext& context, const ViewportInput& input)
   {
      if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || (input.hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)))
      {
         return false;
      }
      const std::vector<int> sources = selectedObjects(context);
      context.hint = sources.empty() ? "Scatter: select the objects to scatter first" : "Scatter: click the ground the copies go on";
      if (input.left_clicked && input.hovered && !sources.empty())
      {
         const int id = input.object_at(input.mouse);
         if (canBeGround(context, sources, id))
         {
            _ground = id;
            run(context, sources);
         }
      }
      return true;
   }

   void drawOptions(EditorContext& context)
   {
      ImGui::TextWrapped(
         "Spreads copies of the selected objects over another one, each touching it. Select the objects, then click the ground in "
         "the viewport, or choose it here and press Scatter."
      );
      const std::vector<int> sources = selectedObjects(context);
      drawGroundChoice(context, sources);
      ImGui::Checkbox("As one field", &_as_field);
      widgets::tooltip(
         "Makes the copies by formula: thousands draw fast and export small, but none of them can be moved on its own. Off places up to "
         "500 separate objects."
      );
      ImGui::Checkbox("By density", &_by_density);
      widgets::tooltip("Set how many copies there are per area instead of in all");
      if (_by_density)
      {
         numberRow("Density", &_density, 0.01f, 1000.0f, 0.5f, "%.2f", "Copies per 100 x 100 mm of ground");
      }
      else
      {
         wholeNumberRow(
            "Copies",
            &_settings.count,
            1,
            _as_field ? most_field_copies : scatter::max_copies,
            "How many copies to place, as far as they fit"
         );
      }
      numberRow("Smallest", &_settings.min_size, 0.01f, 100.0f, 0.05f, "%.2f", "The smallest copy, as a share of the original");
      numberRow("Largest", &_settings.max_size, 0.01f, 100.0f, 0.05f, "%.2f", "The largest copy, as a share of the original");
      numberRow(
         "Random turn",
         &_settings.turn_degrees,
         0.0f,
         360.0f,
         5.0f,
         "%.0f\xc2\xb0",
         "Copies are turned about the vertical by up to this much"
      );
      numberRow(
         "Random tilt", &_settings.tilt_degrees, 0.0f, 180.0f, 5.0f, "%.0f\xc2\xb0", "Copies lean over by up to this much, in any direction"
      );
      const DisplayUnit unit = context.settings.display_unit;
      if (_as_field)
      {
         numberRow("Disorder", &_settings.disorder, 0.0f, 1.0f, 0.05f, "%.2f", "0 puts the copies in rows, 1 anywhere");
         wholeNumberRow(
            "Ground detail",
            &_settings.ground_points,
            2,
            HeightGrid::max_points,
            "At how many places along each side the ground is measured. The field does not see bumps between them."
         );
      }
      else
      {
         widgets::lengthField("Spacing", &_settings.spacing, 1, unit, 0.0f, FLT_MAX);
         widgets::tooltip("How much ground stays free between two copies at least");
      }
      drawArea(unit);
      numberRow(
         "Brightness +/-",
         &_settings.brightness_variation,
         0.0f,
         1.0f,
         0.05f,
         "%.2f",
         "Each copy gets brighter or darker by up to this share"
      );
      numberRow(
         "Hue +/-",
         &_settings.hue_variation_degrees,
         0.0f,
         180.0f,
         1.0f,
         "%.0f\xc2\xb0",
         "Each copy's colours move round the colour circle by up to this much"
      );
      widgets::lengthField("Sink depth", &_settings.sink, 1, unit, -FLT_MAX, FLT_MAX);
      widgets::tooltip("How deep a copy of the original size sits in the ground; smaller copies sink less");
      numberRow("Max slope", &_settings.max_slope_degrees, 0.0f, 90.0f, 5.0f, "%.0f\xc2\xb0", "Ground steeper than this stays free");
      ImGui::Checkbox("Lie with the slope", &_settings.follow_slope);
      widgets::tooltip("Copies lean with the ground; off keeps them upright, such as posts or plants");
      ImGui::Checkbox("Keep clear of other objects", &_settings.avoid_others);
      widgets::tooltip("Leaves ground free that something else stands on. Turn it off to scatter under water or a roof.");
      numberRow(
         "In patches",
         &_settings.patches,
         0.0f,
         1.0f,
         0.05f,
         "%.2f",
         "Gathers the copies in loose patches: 0 spreads them evenly, 1 leaves the ground bare between the patches"
      );
      ImGui::BeginDisabled(_settings.patches <= 0.0f);
      widgets::lengthField("Patch size", &_settings.patch_size, 1, unit, 0.1f, FLT_MAX);
      widgets::tooltip("About how wide a patch is");
      ImGui::EndDisabled();
      wholeNumberRow("Seed", &_settings.seed, 0, 9999, "Another number gives another arrangement, the same number the same one");
      ImGui::Checkbox("Replace the last result", &_replace);
      widgets::tooltip("Scattering again takes the copies made last away first, to try other settings");

      ImGui::BeginDisabled(!canBeGround(context, sources, _ground) || sources.empty());
      if (ImGui::Button(ICON_FA_SEEDLING "  Scatter"))
      {
         run(context, sources);
      }
      ImGui::EndDisabled();
      widgets::tooltip(
         "Puts the copies into a new group, in patches of neighbours. They are ordinary objects: move, change or delete any of them. "
         "A field is one object; its settings are in the Modify panel."
      );
   }

private:
   static bool numberRow(const char* label, float* value, float low, float high, float step, const char* format, const char* tip)
   {
      widgets::rowLabel(label);
      widgets::NumberSpec spec;
      spec.format = format;
      spec.min_value = low;
      spec.max_value = high;
      spec.step = step;
      ImGui::PushID(label);
      const bool changed = widgets::numberValue("##value", value, 1, spec);
      ImGui::PopID();
      widgets::tooltip(tip);
      return changed;
   }

   static void wholeNumberRow(const char* label, int* value, int low, int high, const char* tip)
   {
      auto number = static_cast<float>(*value);
      if (numberRow(label, &number, static_cast<float>(low), static_cast<float>(high), 1.0f, "%.0f", tip))
      {
         *value = static_cast<int>(number + 0.5f);
      }
   }

   void drawArea(DisplayUnit unit)
   {
      static constexpr const char* names[] = {"Whole ground", "Rectangle", "Circle"};
      auto shape = static_cast<int>(_settings.area.shape);
      widgets::rowLabel("Area");
      if (ImGui::Combo("##area", &shape, names, IM_ARRAYSIZE(names)))
      {
         _settings.area.shape = static_cast<scatter::AreaShape>(shape);
      }
      widgets::tooltip("Which part of the ground gets copies");
      if (_settings.area.shape != scatter::AreaShape::WholeGround)
      {
         widgets::lengthField("Area middle", &_settings.area.center.x, 2, unit, -FLT_MAX, FLT_MAX);
         widgets::lengthField("Area size", &_settings.area.size.x, 2, unit, 0.001f, FLT_MAX);
      }
      widgets::lengthField("Soft edge", &_settings.area.soft_edge_mm, 1, unit, 0.0f, FLT_MAX);
      widgets::tooltip("Over this distance towards the border of the area the copies get fewer and fewer");
   }

   static bool canBeGround(const EditorContext& context, const std::vector<int>& sources, int id)
   {
      const Scene& scene = context.document.scene();
      const SceneObject* object = scene.find(id);
      const auto path = scene.pathTo(id);
      return (object != nullptr) && (id > 0) && hasVisibleGeometry(*object) &&
             std::ranges::none_of(path, [&](const SceneObject* parent) { return std::ranges::count(sources, parent->id) > 0; });
   }

   void drawGroundChoice(const EditorContext& context, const std::vector<int>& sources)
   {
      const SceneObject* ground = canBeGround(context, sources, _ground) ? context.document.scene().find(_ground) : nullptr;
      widgets::rowLabel("Ground");
      if (ImGui::BeginCombo("##ground", (ground != nullptr) ? ground->name.c_str() : "Choose or click it"))
      {
         for (const auto& object : context.document.scene().root().children)
         {
            if (!canBeGround(context, sources, object.id))
            {
               continue;
            }
            ImGui::PushID(object.id);
            if (ImGui::Selectable(object.name.c_str(), object.id == _ground))
            {
               _ground = object.id;
            }
            ImGui::PopID();
         }
         ImGui::EndCombo();
      }
      widgets::tooltip("The object the copies are spread over");
   }

   void run(EditorContext& context, const std::vector<int>& sources)
   {
      Document& document = context.document;
      Scene scene = document.scene();
      if (_replace && (_generation == document.generation()) && (std::ranges::count(sources, _last_group) == 0))
      {
         scene.remove(_last_group);
      }
      scatter::Settings settings = _settings;
      settings.density = _by_density ? _density : 0.0f;
      const ObjectBoundsMap boxes = measuredBoxes(context);
      int placed = 0;
      std::string error;
      std::string notes;
      const int group = _as_field
                           ? placement::scatterField(scene, context.library, sources, _ground, settings, &boxes, placed, notes, error)
                           : placement::scatterOver(scene, context.library, sources, _ground, settings, &boxes, placed, error);
      if (group == 0)
      {
         context.log.add(LogWindow::Level::Error, "Scatter: " + error);
         return;
      }
      // what was scattered stays selected, so the next click scatters it again
      const std::string name = scene.find(group)->name;
      document.scene() = std::move(scene);
      document.touch();
      _last_group = group;
      _generation = document.generation();
      std::string note =
         std::string("Scatter: ") + (_as_field ? "about " : "") + std::to_string(placed) + " copies in the new group \"" + name + "\"";
      if (!notes.empty())
      {
         note += ". " + notes;
      }
      else if (!_as_field && !_by_density && (placed < _settings.count))
      {
         note += "; no more fit";
      }
      context.log.add(LogWindow::Level::Info, note);
   }

   scatter::Settings _settings;
   bool _as_field = false;
   bool _by_density = false;
   float _density = 2.0f;
   int _ground = -1;
   bool _replace = true;
   int _last_group = -1;
   int _generation = -1;  //!< the document the last group is in
};
}  // namespace

namespace groundtools
{
bool canDrop(const EditorContext& context)
{
   return !selectedObjects(context).empty();
}

void dropSelection(EditorContext& context)
{
   const ObjectBoundsMap boxes = measuredBoxes(context);
   std::vector<placement::Drop> drops;
   std::string error;
   if (!placement::dropToGround(
          context.document.scene(), context.library, selectedObjects(context), context.drop_sink_mm, &boxes, drops, error
       ))
   {
      context.log.add(LogWindow::Level::Error, "Drop to ground: " + error);
      return;
   }
   context.document.touch();
   const auto on_floor = std::ranges::count_if(drops, [](const placement::Drop& drop) { return drop.on_floor; });
   std::string note = "Drop to ground: " + std::to_string(drops.size()) + (drops.size() == 1 ? " object" : " objects");
   if (on_floor > 0)
   {
      note += "; nothing was below " + std::to_string(on_floor) + " of them, so the floor (z = 0) holds them";
   }
   context.log.add(LogWindow::Level::Info, note);
}

void addGroundTools(EditorExtensions& extensions)
{
   MenuItemExtension drop;
   drop.menu_path = "Edit/Drop to ground";
   drop.icon = ICON_FA_WEIGHT_HANGING;
   drop.tooltip =
      "Lets the selected objects fall until they touch what lies below them, uneven ground included; without anything below, the "
      "floor at height 0 holds them. The Modify panel sets how deep they sink in.";
   drop.show_in_toolbar = true;
   drop.run = [](EditorContext& context) { dropSelection(context); };
   drop.is_enabled = [](const EditorContext& context) { return canDrop(context); };
   extensions.addMenuItem(std::move(drop));

   auto tool = std::make_shared<ScatterTool>();
   ViewportToolExtension scatter_tool;
   scatter_tool.id = scatter_tool_id;
   scatter_tool.name = "Scatter";
   scatter_tool.icon = ICON_FA_SEEDLING;
   scatter_tool.tooltip = "Spread copies of the selected objects over another one: stones on sand, plants on a hill";
   scatter_tool.update = [tool](EditorContext& context, const ViewportInput& input) { return tool->update(context, input); };
   scatter_tool.draw_options = [tool](EditorContext& context) { tool->drawOptions(context); };
   extensions.addViewportTool(std::move(scatter_tool));
}
}  // namespace groundtools
