#include "editor/modifypanel.h"
#include "editor/surfacemapediting.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>
#include <imgui_stdlib.h>
#include <cctype>
#include <fstream>
#include "editor/filedialog.h"
#include "editor/groundtools.h"
#include "gpu/image.h"

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/filepaths.h"
#include "core/sculpt.h"
#include "core/stackrules.h"
#include "core/wear.h"
#include "editor/drivesection.h"
#include "editor/editorextensions.h"
#include "editor/guidemarks.h"
#include "editor/modifiericons.h"
#include "editor/pointlisteditor.h"
#include "editor/profileplane.h"
#include "editor/scenecommands.h"
#include "editor/shadowboxediting.h"
#include "editor/skeletonediting.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
const char* const stack_payload = "STACK_ENTRY";

// the mode already shows as the Add/Subtract/Intersect buttons, so the dropdown names only the blend style
std::string blendLabel(const NodeType& operation)
{
   auto label = operation.blend;
   if (!label.empty())
   {
      label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
   }
   return label;
}
constexpr float rotation_speed_degrees = 0.5f;
constexpr float scale_speed = 0.005f;
constexpr float min_scale = 0.001f;
constexpr float max_scale = 1000.0f;
// A material layer's amount: a slider from 0 to 1 whose arrows step by 0.05.
constexpr widgets::NumberSpec amount_field{"%.2f", nullptr, 0.0f, 0.05f, 0.0f, 1.0f, true};
constexpr float max_stack_rows = 8.0f;
constexpr float lift_line_thickness = 2.0f;
constexpr float problem_banner_alpha = 0.85f;
constexpr std::string_view image_texture_requester = "image texture";

/// \brief explains in plain words why a modifier cannot go at an insert position.
std::string refusalReason(const SceneObject& object, const NodeLibrary& library, const NodeType& modifier, int position)
{
   if (modifier.isLift())
   {
      return (liftIndex(object, library) >= 0) ? "This shape already has a modifier that makes it a solid."
                                               : "Extrude, Revolve, Helix Sweep and Growing Spiral work on 2D profiles only.";
   }
   if (spaceAt(object, library, position) == StackSpace::Profile2d)
   {
      return "Below the lift the shape is still 2D: only 2D modifiers fit here. Select an entry above the lift to add 3D modifiers.";
   }
   return "This is a 2D modifier: it works only below the lift of a 2D profile.";
}

void drawMissingType(const NodeInstance& instance)
{
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().warning);
   ImGui::TextWrapped(
      ICON_FA_TRIANGLE_EXCLAMATION "  Node type \"%s\" is not in the library. Its values are kept as they are.", instance.type_id.c_str()
   );
   ImGui::PopStyleColor();
}
}  // namespace

void ModifyPanel::draw(EditorContext& context)
{
   if (!ImGui::Begin(panel_names::modify))
   {
      ImGui::End();
      return;
   }
   drawToolOptions(context);
   SceneObject* object = context.document.scene().find(context.document.primary());
   if (object == nullptr)
   {
      _object_id = -1;
      drawWithoutSelection(context);
      ImGui::End();
      return;
   }
   if (object->id != _object_id)
   {
      context.surface_map_gizmo = -1;
      _object_id = object->id;
      // the shape's own values have their page, so the Modifiers page opens at the modifier on top
      _stack_index = static_cast<int>(object->modifiers.size()) - 1;
      _layer_index = 0;
      context.outline_point = -1;
   }
   if (context.properties_page == PropertiesPage::Modifiers)
   {
      _stack_index = static_cast<int>(object->modifiers.size()) - 1;  // the one that was just added
   }
   _stack_index = std::min(_stack_index, static_cast<int>(object->modifiers.size()) - 1);
   if (context.document.selection().size() > 1)
   {
      ImGui::TextDisabled("%d objects selected; showing the last one.", static_cast<int>(context.document.selection().size()));
   }

   drawName(context, *object);
   if (object->kind == SceneObject::Kind::Light)
   {
      // A light has no operation, modifiers or material: its parameters and its placement are all there is.
      drawLight(context, *object);
      drawTransform(context, *object);
      ImGui::End();
      return;
   }
   drawStackProblem(context, *object);
   drawPages(context, *object);
   ImGui::End();
}

void ModifyPanel::drawPages(EditorContext& context, SceneObject& object)
{
   // filled like every other pressed choice, so the open page stands out
   ImGui::PushStyleColor(ImGuiCol_TabSelected, theme::colors().accent);
   ImGui::PushStyleColor(ImGuiCol_Tab, theme::colors().field_background);
   const bool open = ImGui::BeginTabBar("##pages");
   ImGui::PopStyleColor(2);
   if (!open)
   {
      return;
   }
   const std::optional<PropertiesPage> asked = std::exchange(context.properties_page, std::nullopt);
   const auto page = [&](PropertiesPage which, const char* label)
   {
      ImGui::PushStyleColor(ImGuiCol_TabSelected, theme::colors().accent);
      ImGui::PushStyleColor(ImGuiCol_Tab, theme::colors().field_background);
      const bool shown = ImGui::BeginTabItem(label, nullptr, (asked == which) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None);
      ImGui::PopStyleColor(2);
      return shown;
   };
   if (page(PropertiesPage::Shape, (object.kind == SceneObject::Kind::Group) ? "Group###shape" : "Shape###shape"))
   {
      drawOperation(context, object);
      const ImVec2 values_min = ImGui::GetCursorScreenPos();
      const float values_width = ImGui::GetContentRegionAvail().x;
      drawShapeValues(context, object);
      guidemarks::area("values", values_min, {values_min.x + values_width, ImGui::GetItemRectMax().y});
      drawTransform(context, object);
      drivesection::draw(context, object);  // a gear added beside it moves the objects in memory
      ImGui::EndTabItem();
   }
   // looked up again: the first page may have moved the objects in memory
   SceneObject* current = context.document.scene().find(_object_id);
   const std::size_t count = (current != nullptr) ? current->modifiers.size() : 0;
   const std::string modifiers = (count > 0) ? ("Modifiers (" + std::to_string(count) + ")###modifiers") : "Modifiers###modifiers";
   if ((current != nullptr) && page(PropertiesPage::Modifiers, modifiers.c_str()))
   {
      drawModifierList(context, *current);
      drawStack(context, *current);
      drawStackEntryValues(context, *current);
      ImGui::EndTabItem();
   }
   const bool has_material =
      (current != nullptr) && ((current->kind == SceneObject::Kind::Shape) || (current->kind == SceneObject::Kind::Volume));
   if (has_material && page(PropertiesPage::Material, "Material###material"))
   {
      drawMaterial(context, *current);
      ImGui::EndTabItem();
   }
   ImGui::EndTabBar();
}

void ModifyPanel::drawWithoutSelection(EditorContext& context)
{
   if (!context.surrounding)
   {
      ImGui::TextDisabled("Nothing selected.");
      ImGui::Spacing();
      ImGui::TextWrapped("Click an object in the viewport or in the Scene list to change it here.");
      ImGui::Spacing();
      ImGui::TextWrapped("To add one, pick a shape in the Create panel on the left.");
      ImGui::Spacing();
      ImGui::TextWrapped("Looking for something? Find (Ctrl+F) knows where everything is.");
      ImGui::Spacing();
      if (ImGui::Button(ICON_FA_SIGNS_POST "  Show me how..."))
      {
         context.commands.post(Command::ShowHowTo);
      }
      return;
   }
   switch (*context.surrounding)
   {
      case Surrounding::Sky:
         drawSky(context);
         break;
      case Surrounding::Water:
         drawWater(context);
         break;
      case Surrounding::Picture:
         drawPictureSettings(context);
         break;
   }
}

void ModifyPanel::drawName(EditorContext& context, SceneObject& object)
{
   ImGui::PushFont(theme::titleFont());
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::InputText("##name", &object.name))
   {
      context.document.touch();
   }
   ImGui::PopFont();
   widgets::tooltip("Object name");
}

void ModifyPanel::drawSky(EditorContext& context)
{
   widgets::sectionHeading("Sky and sun");
   Sky& sky = context.document.scene().picture.sky;
   widgets::rowLabel("On");
   bool changed = ImGui::Checkbox("##sky_on", &sky.enabled);
   widgets::tooltip("Lights the whole scene with a sky and its sun, here and in path traced pictures.\nIt replaces the studio backdrop.");
   ImGui::BeginDisabled(!sky.enabled);
   const auto value = [&](const char* label, const char* id, float& number, float most, const char* format, const char* tip)
   {
      widgets::rowLabel(label);
      widgets::NumberSpec spec;
      spec.format = format;
      spec.speed = most / 400.0f;
      spec.step = (most > Sky::max_variation) ? 5.0f : ((most > 2.0f) ? 1.0f : 0.05f);
      spec.min_value = 0.0f;
      spec.max_value = most;
      spec.slider = true;
      changed = widgets::numberValue(id, &number, 1, spec) || changed;
      widgets::tooltip(tip);
   };
   value("Sun direction", "##sun_turn", sky.sun_turn_degrees, 360.0f, "%.0f\xc2\xb0", "Where the sun stands: 0 is towards X, 90 towards Y");
   value(
      "Sun height",
      "##sun_height",
      sky.sun_height_degrees,
      90.0f,
      "%.0f\xc2\xb0",
      "Above the horizon: low is a warm evening with long shadows, high is noon"
   );
   value("Brightness", "##sky_brightness", sky.brightness, 2.0f, "%.2f", "Of the sky and the sun together");
   value("Haze", "##sky_haze", sky.haze, 1.0f, "%.2f", "0 is clear air with a deep blue sky, 1 a milky day");
   value("Blue", "##sky_blue", sky.blue, 1.0f, "%.2f", "0 is the natural sky, 1 the deepest blue");
   value(
      "Horizon blue", "##sky_horizon_blue", sky.horizon_blue, 1.0f, "%.2f", "0 is a pale horizon, 1 keeps the sky blue all the way down"
   );
   value("Clouds", "##sky_clouds", sky.clouds, 1.0f, "%.2f", "0 is a clear sky, 1 is overcast");
   value("Horizon clouds", "##sky_horizon_clouds", sky.horizon_clouds, 1.0f, "%.2f", "A bank of clouds low over the horizon: 0 is none");
   ImGui::BeginDisabled((sky.clouds <= 0.0f) && (sky.horizon_clouds <= 0.0f));
   value("Cloud variation", "##sky_cloud_variation", sky.cloud_variation, Sky::max_variation, "%.2f", "Every number gives other clouds");
   value("Cloud stretch", "##sky_cloud_stretch", sky.cloud_stretch, 1.0f, "%.2f", "0 is heaped clouds, 1 long flat bands");
   value(
      "Cloud direction",
      "##sky_cloud_direction",
      sky.cloud_direction_degrees,
      360.0f,
      "%.0f\xc2\xb0",
      "The way long clouds run: 0 is along X, 90 along Y. It turns all clouds around you"
   );
   ImGui::EndDisabled();
   ImGui::EndDisabled();
   if (changed)
   {
      context.document.touch();
   }
}

void ModifyPanel::drawWater(EditorContext& context)
{
   widgets::sectionHeading("Water");
   Water& water = context.document.scene().picture.water;
   widgets::rowLabel("On");
   bool changed = ImGui::Checkbox("##water_on", &water.enabled);
   widgets::tooltip("Fills the scene with water up to a level: a sea, a lake or puddles.\nWhat lies in it shows through.");
   ImGui::BeginDisabled(!water.enabled);
   const auto number_row = [&](const char* label, const char* id, float& number, float least, float most, float speed, const char* tip)
   {
      widgets::rowLabel(label);
      widgets::NumberSpec spec;
      spec.format = "%.1f";
      spec.speed = speed;
      spec.step = 10.0f * speed;
      spec.min_value = least;
      spec.max_value = most;
      changed = widgets::numberValue(id, &number, 1, spec) || changed;
      widgets::tooltip(tip);
   };
   const auto length = [&](const char* label, const char* id, float& number, float least, float speed, const char* tip)
   { number_row(label, id, number, least, 1.0e6f, speed, tip); };
   length("Level", "##water_level", water.level, -1.0e6f, 1.0f, "Height of the calm surface, mm");
   length("Wave height", "##water_wave_height", water.wave_height, 0.0f, 0.2f, "Of the crests above the level, mm");
   length("Wave length", "##water_wave_length", water.wave_length, 1.0f, 10.0f, "From crest to crest of the longest waves, mm");
   length(
      "Wave direction",
      "##water_wave_turn",
      water.wave_turn_degrees,
      0.0f,
      1.0f,
      "Where the waves run, degrees: 0 is towards X, 90 towards Y"
   );
   number_row(
      "Wave stretch",
      "##water_stretch",
      water.wave_stretch,
      1.0f,
      20.0f,
      0.1f,
      "How many times longer the waves are along Stretch direction.\n1 leaves them, 4 makes long flat swell."
   );
   ImGui::BeginDisabled(water.wave_stretch <= 1.0f);
   length(
      "Stretch direction",
      "##water_stretch_turn",
      water.stretch_turn_degrees,
      0.0f,
      1.0f,
      "Which way the stretched waves lie, degrees: 0 is along X, 90 along Y"
   );
   ImGui::EndDisabled();
   widgets::rowLabel("Colour");
   changed = ImGui::ColorEdit3("##water_color", &water.color.x, ImGuiColorEditFlags_Float) || changed;
   widgets::tooltip("What something white looks like through Clear depth of water");
   length("Clear depth", "##water_clear", water.clear_depth, 1.0f, 10.0f, "How much water gives things its colour, mm: more is clearer");
   length(
      "Deep from",
      "##water_deep_depth",
      water.deep_depth,
      0.0f,
      10.0f,
      "Depth from which only the deep colour is left, mm.\n0 keeps one colour everywhere."
   );
   ImGui::BeginDisabled(water.deep_depth <= 0.0f);
   widgets::rowLabel("Deep colour");
   changed = ImGui::ColorEdit3("##water_deep_color", &water.deep_color.x, ImGuiColorEditFlags_Float) || changed;
   widgets::tooltip("Takes the place of Colour where the water is deep");
   ImGui::EndDisabled();
   length("Foam", "##water_foam", water.foam, 0.0f, 1.0f, "How far foam reaches from whatever the water touches, mm");
   length("Splash", "##water_splash", water.splash, 0.0f, 1.0f, "How far things are wet above the waves, mm");
   length(
      "Breaker height",
      "##water_breaker",
      water.breaker_height,
      0.0f,
      0.5f,
      "Waves that break in a white line along the shore: their height, mm.\n0 for none."
   );
   ImGui::BeginDisabled(water.breaker_height <= 0.0f);
   length(
      "Breaker distance", "##water_breaker_distance", water.breaker_distance, 1.0f, 10.0f, "From the shore to the first white line, mm"
   );
   widgets::rowLabel("Breaker gaps");
   changed = ImGui::SliderFloat("##water_breaker_gaps", &water.breaker_gaps, 0.0f, 1.0f, "%.2f") || changed;
   widgets::tooltip("How much of the white line is missing: 0 is unbroken, 1 is hardly there");
   widgets::rowLabel("Breaker lines");
   changed = ImGui::SliderInt("##water_breaker_lines", &water.breaker_lines, 1, Water::max_breaker_lines) || changed;
   widgets::tooltip("How many white lines stand one behind the other");
   ImGui::EndDisabled();
   ImGui::EndDisabled();
   if (changed)
   {
      water::clamp(water);
      context.document.touch();
   }
}

void ModifyPanel::drawPictureSettings(EditorContext& context)
{
   widgets::sectionHeading("Final picture");
   widgets::rowLabel("Remove grain");
   if (ImGui::Checkbox("##denoise", &context.document.scene().picture.denoise))
   {
      context.document.touch();
   }
   widgets::tooltip(
      "Pictures drawn with isoform_cli render --path-trace, or by an agent, are cleaned of the grain that is left, so a\n"
      "draft of 16 to 64 passes is usable. The view here does not change. Fine detail may come out soft in short drafts."
   );
}

void ModifyPanel::drawLight(EditorContext& context, SceneObject& object)
{
   widgets::sectionHeading("Light");
   Light& light = object.light;
   const char* const type_names[] = {"Sun (parallel)", "Omni (point)", "Spot (cone)"};
   const char* current = type_names[static_cast<int>(light.type)];
   widgets::rowLabel("Type");
   ImGui::SetNextItemWidth(-FLT_MIN);
   bool changed = false;
   if (ImGui::BeginCombo("##light_type", current))
   {
      for (int i = 0; i < 3; ++i)
      {
         const auto type = static_cast<LightType>(i);
         if (ImGui::Selectable(type_names[i], light.type == type))
         {
            light.type = type;
            changed = true;
         }
      }
      ImGui::EndCombo();
   }
   widgets::tooltip(
      "Sun: parallel light from far away, like daylight.\nOmni: a lamp shining in all directions.\nSpot: a cone, like a stage light.\n\n"
      "Sun and Spot shine along the object's own -Z axis: use Rotate (E) to aim them."
   );

   widgets::rowLabel("On");
   changed = ImGui::Checkbox("##light_on", &object.visible) || changed;
   widgets::tooltip("Off keeps the light in the scene but stops it shining");

   widgets::rowLabel("Colour");
   changed = ImGui::ColorEdit3("##light_color", &light.color.x, ImGuiColorEditFlags_Float) || changed;
   widgets::tooltip("Colour of the light; warm for lamplight, cool for moonlight");

   widgets::rowLabel("Multiplier");
   widgets::NumberSpec intensity;
   intensity.format = "%.2f";
   intensity.speed = 0.01f;
   intensity.step = 0.1f;
   intensity.min_value = 0.0f;
   intensity.max_value = 100.0f;
   changed = widgets::numberValue("##light_intensity", &light.intensity, 1, intensity) || changed;
   widgets::tooltip("Brightness: 1 is normal, 0 is off");

   widgets::rowLabel("Shadows");
   changed = ImGui::Checkbox("Cast##light_shadows", &light.cast_shadows) || changed;
   widgets::tooltip("Cast shadows from this light. The first two shadow-casting lights are used.");

   if (light.type != LightType::Directional)
   {
      changed = widgets::lengthField("Range", &light.range, 1, context.settings.display_unit, 1.0f, FLT_MAX) || changed;
      widgets::tooltip("How far the light reaches before it fades out completely");
   }

   if (light.type == LightType::Spot)
   {
      widgets::rowLabel("Hotspot");
      widgets::NumberSpec angle;
      angle.format = "%.1f\xc2\xb0";
      angle.speed = 0.2f;
      angle.step = 1.0f;
      angle.min_value = 0.0f;
      angle.max_value = Light::max_hotspot_degrees;
      changed = widgets::numberValue("##light_hotspot", &light.hotspot_degrees, 1, angle) || changed;
      widgets::rowLabel("Falloff");
      changed = widgets::numberValue("##light_falloff", &light.falloff_degrees, 1, angle) || changed;
      widgets::tooltip("Hotspot: full brightness inside this angle\nFalloff: no light outside this angle, and a soft edge between");
   }

   changed = widgets::lengthField("Size", &light.softness, 1, context.settings.display_unit, 1.0f, 5000.0f) || changed;
   widgets::tooltip("How large the lamp is: a larger light makes a wider, softer shadow edge (3ds Max's shadow Size)");
   if (changed)
   {
      clampLight(light);
      context.document.touch();
   }
}

void ModifyPanel::drawOperation(EditorContext& context, SceneObject& object)
{
   widgets::sectionHeading("Combine");
   const bool is_base = scenecommands::isBase(context.document.scene(), object.id);
   const BooleanMode current = scenecommands::operationMode(object, context.library);
   ImGui::BeginDisabled(is_base);
   if (const auto clicked = widgets::modeButtonRow(current); clicked && (*clicked != current))
   {
      scenecommands::setOperationMode(object, context.library, *clicked);
      context.document.touch();
   }
   ImGui::EndDisabled();
   if (is_base)
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().text_dim);
      ImGui::TextWrapped(ICON_FA_CIRCLE_INFO "  The first shape here: the ones below it in the Scene list are added to it or cut from it.");
      ImGui::PopStyleColor();
      return;
   }

   const NodeType* operation = context.library.find(object.operation.type_id);
   const auto styles = context.library.operationsFor(current);
   widgets::rowLabel("Blend");
   const auto current_label = (operation != nullptr) ? blendLabel(*operation) : object.operation.type_id;
   const bool blend_open = ImGui::BeginCombo("##blend", current_label.c_str());
   if (!blend_open)
   {
      guidemarks::item("blend");
   }
   if (blend_open)
   {
      for (const NodeType* style : styles)
      {
         if (ImGui::Selectable(blendLabel(*style).c_str(), style == operation))
         {
            scenecommands::setOperation(object, context.library, *style);
            context.document.touch();
         }
      }
      ImGui::EndCombo();
   }
   widgets::tooltip(
      "How the edge between this object and the ones above it looks: sharp, smooth (a fillet) or chamfered. An added object can also "
      "be heaped: the ground above it in the list, such as sand or snow, rises around it in a soft slope."
   );
   ImGui::PushID("operation");
   drawValues(context, object.operation);
   ImGui::PopID();
}

void ModifyPanel::drawModifierList(EditorContext& context, SceneObject& object)
{
   ImGui::Spacing();
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::BeginCombo("##modifier_list", ICON_FA_PLUS "  Add modifier", ImGuiComboFlags_HeightLarge))
   {
      std::map<std::string, std::vector<const NodeType*>> by_category;
      for (const NodeType* type : context.library.offered(NodeKind::Modifier))
      {
         by_category[type->category.empty() ? "Other" : type->category].push_back(type);
      }
      for (const auto& [category, types] : by_category)
      {
         ImGui::SeparatorText(category.c_str());
         for (const NodeType* type : types)
         {
            const int position = _stack_index + 1;
            const bool allowed = canInsertModifier(object, context.library, *type, position);
            if (!allowed)
            {
               // Shown greyed rather than hidden, so people learn where a modifier would fit.
               ImGui::BeginDisabled();
               modifiericons::selectable(*type);
               ImGui::EndDisabled();
               if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
               {
                  ImGui::SetTooltip("%s", refusalReason(object, context.library, *type, position).c_str());
               }
               continue;
            }
            if (modifiericons::selectable(*type))
            {
               // As in 3ds Max, a new modifier goes directly above the selected stack entry.
               const int index = _stack_index + 1;
               object.modifiers.insert(object.modifiers.begin() + index, NodeInstance::fromType(*type));
               surfacemapediting::fitToObject(context, object, object.modifiers[static_cast<std::size_t>(index)]);
               _stack_index = index;
               context.document.touch();
            }
         }
      }
      ImGui::EndCombo();
   }
   widgets::tooltip(
      "Adds a modifier above the selected stack entry. Modifiers bend, twist, repeat or shell the shape without changing it underneath."
   );
}

void ModifyPanel::drawStack(EditorContext& context, SceneObject& object)
{
   const float row_height = ImGui::GetFrameHeight();
   const float rows = std::min(static_cast<float>(object.modifiers.size() + 1), max_stack_rows);
   std::optional<int> remove_index;
   std::optional<std::pair<int, int>> reorder;
   const int lift = liftIndex(object, context.library);

   ImGui::BeginChild("##stack", {0, rows * row_height + 2.0f * ImGui::GetStyle().WindowPadding.y}, ImGuiChildFlags_Borders);
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 0});
   for (int index = static_cast<int>(object.modifiers.size()) - 1; index >= -1; --index)
   {
      ImGui::PushID(index);
      const bool is_base = (index < 0);
      const ImVec2 row_start = ImGui::GetCursorScreenPos();
      if (ImGui::Selectable("##entry", _stack_index == index, ImGuiSelectableFlags_AllowOverlap, {0, row_height}))
      {
         _stack_index = index;
      }
      if (!is_base)
      {
         if (ImGui::BeginDragDropSource())
         {
            ImGui::SetDragDropPayload(stack_payload, &index, sizeof(index));
            const NodeType* type = context.library.find(object.modifiers[static_cast<std::size_t>(index)].type_id);
            ImGui::Text("%s  %s", modifiericons::glyphOf(type), (type != nullptr) ? type->name.c_str() : "Modifier");
            ImGui::EndDragDropSource();
         }
         if (ImGui::BeginDragDropTarget())
         {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(stack_payload))
            {
               reorder = std::pair{*static_cast<const int*>(payload->Data), index};
            }
            ImGui::EndDragDropTarget();
         }
      }
      if (ImGui::IsItemHovered())
      {
         context.hint =
            is_base ? "The shape itself: a new modifier goes right above it" : "Drag to reorder the modifier | light bulb: on/off";
      }

      ImGui::SetCursorScreenPos(row_start);
      ImGui::PushStyleColor(ImGuiCol_Button, {0, 0, 0, 0});
      float name_end = row_start.x;
      if (is_base)
      {
         ImGui::Dummy({row_height, row_height});
         ImGui::SameLine(0, 0);
         ImGui::AlignTextToFramePadding();
         if (object.kind == SceneObject::Kind::Group)
         {
            ImGui::Text(ICON_FA_FOLDER "  Group (%d objects)", static_cast<int>(object.children.size()));
         }
         else if (object.kind == SceneObject::Kind::Volume)
         {
            ImGui::TextUnformatted(ICON_FA_HAND_DOTS "  Sculpt");
         }
         else
         {
            const NodeType* type = context.library.find(object.shape.type_id);
            ImGui::Text(ICON_FA_CUBE "  %s", (type != nullptr) ? type->name.c_str() : object.shape.type_id.c_str());
         }
      }
      else
      {
         NodeInstance& modifier = object.modifiers[static_cast<std::size_t>(index)];
         ImGui::PushStyleColor(ImGuiCol_Text, modifier.enabled ? theme::colors().warning : theme::offIcon(theme::colors().text_faint));
         if (ImGui::Button(ICON_FA_LIGHTBULB, {row_height, row_height}))
         {
            modifier.enabled = !modifier.enabled;
            context.document.touch();
         }
         ImGui::PopStyleColor();
         widgets::tooltip(modifier.enabled ? "On: click to turn the modifier off" : "Off: click to turn the modifier on");
         ImGui::SameLine(0, 0);
         const NodeType* type = context.library.find(modifier.type_id);
         modifiericons::drawIcon(
            modifiericons::glyphOf(type), modifier.enabled ? theme::colors().text_dim : theme::offIcon(theme::colors().text_faint)
         );
         ImGui::SameLine(0, 0);
         ImGui::AlignTextToFramePadding();
         ImGui::PushStyleColor(ImGuiCol_Text, modifier.enabled ? theme::colors().text : theme::colors().text_faint);
         ImGui::TextUnformatted((type != nullptr) ? type->name.c_str() : modifier.type_id.c_str());
         name_end = ImGui::GetItemRectMax().x;
         ImGui::PopStyleColor();
         ImGui::SameLine(ImGui::GetContentRegionMax().x - row_height);
         ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().text_dim);
         if (ImGui::Button(ICON_FA_TRASH_CAN, {row_height, row_height}))
         {
            remove_index = index;
         }
         ImGui::PopStyleColor();
         widgets::tooltip("Remove this modifier");
      }
      ImGui::PopStyleColor();
      if ((lift >= 0) && (index == lift))
      {
         // The line between a profile's 2D part and its solid part, so the order of the stack makes sense.
         ImDrawList* draw = ImGui::GetWindowDrawList();
         const float bottom = row_start.y + row_height;
         const float right = row_start.x + ImGui::GetContentRegionAvail().x;
         draw->AddLine({row_start.x, bottom}, {right, bottom}, theme::color(theme::colors().accent), theme::px(lift_line_thickness));
         const float gap = ImGui::GetStyle().ItemSpacing.x;
         const float room = right - row_height - 2.0f * gap - name_end;
         const char* full_label = "3D above / 2D below";
         const char* label = (ImGui::CalcTextSize(full_label).x <= room) ? full_label : "3D / 2D";
         const ImVec2 size = ImGui::CalcTextSize(label);
         const ImVec2 at{right - size.x - row_height - gap, bottom - size.y};
         draw->AddText(at, theme::color(theme::colors().accent), label);
      }
      ImGui::SetCursorScreenPos({row_start.x, row_start.y + row_height});
      ImGui::Dummy({0, 0});
      ImGui::PopID();
   }
   ImGui::PopStyleVar();
   ImGui::EndChild();

   if (remove_index.has_value())
   {
      object.modifiers.erase(object.modifiers.begin() + *remove_index);
      _stack_index = std::min(_stack_index, static_cast<int>(object.modifiers.size()) - 1);
      context.document.touch();
   }
   else if (reorder.has_value() && (reorder->first != reorder->second))
   {
      NodeInstance moved = object.modifiers[static_cast<std::size_t>(reorder->first)];
      object.modifiers.erase(object.modifiers.begin() + reorder->first);
      object.modifiers.insert(object.modifiers.begin() + reorder->second, std::move(moved));
      _stack_index = reorder->second;
      context.document.touch();
   }
}

void ModifyPanel::drawStackEntryValues(EditorContext& context, SceneObject& object)
{
   if (_stack_index >= 0)
   {
      NodeInstance& modifier = object.modifiers[static_cast<std::size_t>(_stack_index)];
      const NodeType* type = context.library.find(modifier.type_id);
      widgets::sectionHeading((type != nullptr) ? type->name.c_str() : "Modifier");
      ImGui::PushID("modifier");
      ImGui::PushID(_stack_index);
      drawValues(context, modifier);
      if ((type != nullptr) && type->reads_pattern)
      {
         drawDisplacementPattern(context, modifier);
      }
      surfacemapediting::drawSection(context, object, _stack_index);
      ImGui::PopID();
      ImGui::PopID();
      return;
   }
   ImGui::Spacing();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().text_dim);
   ImGui::TextWrapped(
      object.modifiers.empty() ? "Modifiers bend, twist, repeat or hollow the shape. They can be changed or removed at any time."
                               : "The shape itself. Its sizes are on the Shape page."
   );
   ImGui::PopStyleColor();
}

void ModifyPanel::drawShapeValues(EditorContext& context, SceneObject& object)
{
   if (object.kind == SceneObject::Kind::Group)
   {
      shadowboxediting::drawGroupSection(context, object);
      return;
   }
   if (object.kind == SceneObject::Kind::Volume)
   {
      drawVolume(context, object);
      return;
   }
   shadowboxediting::drawSilhouetteNote(context, object);
   const NodeType* type = context.library.find(object.shape.type_id);
   widgets::sectionHeading((type != nullptr) ? type->name.c_str() : "Shape");
   ImGui::PushID("shape");
   drawValues(context, object.shape);
   ImGui::PopID();
}

bool ModifyPanel::drawValues(EditorContext& context, NodeInstance& instance)
{
   const NodeType* type = context.library.find(instance.type_id);
   if (type == nullptr)
   {
      drawMissingType(instance);
      return false;
   }
   if (instance.values.size() < type->parameters.size())
   {
      instance.values.resize(type->parameters.size(), glm::vec3(0.0f));
   }
   bool changed = false;
   for (std::size_t i = 0; i < type->parameters.size(); ++i)
   {
      const ParameterSpec& spec = type->parameters[i];
      bool edited = false;
      if (spec.type == ParameterType::Points)
      {
         edited = pointlisteditor::draw(context, spec, instance.points);
      }
      else if (spec.type == ParameterType::Balls)
      {
         edited = skeletonediting::drawList(context, spec, instance.balls);
      }
      else if (spec.type == ParameterType::Text)
      {
         edited = widgets::textParameter(spec, instance.text);
      }
      else
      {
         edited = widgets::parameter(spec, instance.values[i], context.settings.display_unit);
      }
      changed = edited || changed;
   }
   if (changed)
   {
      context.document.touch();
   }
   return changed;
}

void ModifyPanel::drawVolume(EditorContext& context, SceneObject& object)
{
   widgets::sectionHeading("Sculpt");
   if (!object.volume)
   {
      ImGui::TextDisabled("No volume.");
      return;
   }
   const VoxelVolume& volume = *object.volume;
   if (const ViewportToolExtension* tool = (context.extensions != nullptr) ? context.extensions->findTool(sculpt_tool_id) : nullptr)
   {
      const bool active = (context.active_tool == tool->id);
      if (ImGui::Button(active ? ICON_FA_HAND_DOTS "  Stop sculpting" : ICON_FA_HAND_DOTS "  Sculpt", {-FLT_MIN, 0}))
      {
         context.active_tool = active ? std::string() : tool->id;
      }
      widgets::tooltip("Shape the surface with brushes in the viewport; the brushes show here while sculpting");
   }
   widgets::rowLabel("Grid");
   ImGui::Text("%d x %d x %d samples", volume.size.x, volume.size.y, volume.size.z);
   widgets::tooltip("The volume stores the distance to the surface at every grid point; strokes near the border grow it");
   widgets::rowLabel("Detail");
   if (_volume_object != object.id)
   {
      _volume_object = object.id;
      _volume_cell = volume.cell_size;
   }
   widgets::lengthValue("##cell", &_volume_cell, 1, context.settings.display_unit, 0.01f, 100.0f);
   widgets::tooltip("Distance between grid points: smaller keeps finer detail but needs more memory and slower strokes");
   const bool changed_cell = std::abs(_volume_cell - volume.cell_size) > 1e-6f;
   ImGui::BeginDisabled(!changed_cell);
   if (ImGui::Button(ICON_FA_ARROWS_ROTATE "  Resample", {-FLT_MIN, 0}))
   {
      sculpt::resampleObject(object, _volume_cell);
      _volume_cell = object.volume->cell_size;
      context.document.touch();
   }
   ImGui::EndDisabled();
   widgets::tooltip("Samples the volume again with the detail above; finer grids cannot add detail that is not there yet");
}

void ModifyPanel::drawTransform(EditorContext& context, SceneObject& object)
{
   widgets::sectionHeading("Transform");
   Transform& transform = object.transform;
   bool changed = widgets::lengthField("Position", &transform.position.x, 3, context.settings.display_unit, -FLT_MAX, FLT_MAX);
   widgets::tooltip("Position relative to the parent group\nDrag to change, Ctrl+click to type.");
   widgets::rowLabel("Rotation");
   widgets::NumberSpec rotation;
   rotation.format = "%.1f\xc2\xb0";
   rotation.speed = rotation_speed_degrees;
   rotation.step = stepSize(ParameterUnit::Angle, -FLT_MAX, FLT_MAX, 0.0f, widgets::stepSnap());
   changed = widgets::numberValue("##rotation", &transform.rotation_degrees.x, 3, rotation) || changed;
   widgets::tooltip("Rotation in degrees, applied around X, then Y, then Z");
   const bool placed_by_driver = isPlacedByDriver(object.drive);
   object.drive.placed_by_hand = object.drive.placed_by_hand || (changed && placed_by_driver);
   if (object.drive.kind == DriveKind::None)
   {
      widgets::rowLabel("Turn");
      changed = widgets::numberValue("##turn", &transform.turn_degrees, 1, rotation) || changed;
      widgets::tooltip("Turn about the object's own Z axis, like a wheel on its axle; the gears and hands it drives turn along");
   }
   const NodeType* shape_type = context.library.find(object.shape.type_id);
   if ((object.kind == SceneObject::Kind::Shape) && (shape_type != nullptr) && (shape_type->kind == NodeKind::Profile))
   {
      // a profile is drawn flat; the plane choice stands it upright without working out the rotation
      profileplane::Plane plane = profileplane::planeOf(transform.rotation_degrees);
      if (profileplane::drawChoice("Profile plane", plane))
      {
         transform.rotation_degrees = profileplane::rotationFor(plane);
         changed = true;
      }
   }
   widgets::rowLabel("Scale");
   widgets::NumberSpec scale;
   scale.speed = scale_speed;
   scale.step = stepSize(ParameterUnit::Scalar, min_scale, max_scale, 0.0f, widgets::stepSnap());
   scale.min_value = min_scale;
   scale.max_value = max_scale;
   changed = widgets::numberValue("##scale", &transform.scale.x, 3, scale) || changed;
   widgets::tooltip(
      "Scale factor per axis; 1 is the original size.\nUneven scaling makes distances inexact, so prefer the shape's own size values."
   );
   if (changed)
   {
      context.document.touch();
   }
   if (object.kind != SceneObject::Kind::Light)
   {
      drawDropToGround(context);
   }
}

void ModifyPanel::drawDropToGround(EditorContext& context)
{
   widgets::lengthField("Sink depth", &context.drop_sink_mm, 1, context.settings.display_unit, -FLT_MAX, FLT_MAX);
   widgets::tooltip("How deep Drop to ground presses the object into what it lands on");
   ImGui::BeginDisabled(!groundtools::canDrop(context));
   if (ImGui::Button(ICON_FA_WEIGHT_HANGING "  Drop to ground"))
   {
      groundtools::dropSelection(context);
   }
   ImGui::EndDisabled();
   widgets::tooltip("Lets the selected objects fall until they touch what lies below them, or lifts them out of what they sit in");
}

std::string ModifyPanel::layerLabel(const EditorContext& context, const MaterialLayer& layer, bool is_base) const
{
   const NodeType* look = context.library.find(layer.look.type_id);
   std::string label = (look != nullptr) ? look->name : layer.look.type_id;
   if (is_base)
   {
      return label;
   }
   const NodeType* mask = context.library.find(layer.mask.type_id);
   if (mask == nullptr)
   {
      return label + "  (everywhere)";
   }
   return label + (layer.invert_mask ? "  (not on " : "  (on ") + mask->name + ")";
}

void ModifyPanel::drawPreview(EditorContext& context, const SceneObject& object)
{
   const float size = std::min(theme::px(128.f), ImGui::GetContentRegionAvail().x);
   if (size <= 0)
   {
      return;
   }
   ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - size) * 0.5f);
   ImGui::InvisibleButton("##material_ball", {size, size});
   if (!ImGui::IsItemVisible())
   {
      return;
   }
   const auto& doc = context.document;
   if (_ball_revision != doc.revision() || _ball_generation != doc.generation() || _ball_object != object.id)
   {
      _ball_object = object.id;
      _ball_revision = doc.revision();
      _ball_generation = doc.generation();
      _ball_texture = 0;
      std::string error;
      _ball_pending = _ball.request(context.library, object.material, error);
      if (!_ball_pending && !error.empty())
      {
         context.log.add(LogWindow::Level::Error, "Material preview: " + error);
      }
   }
   const bool dragging = ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left);
   if (dragging)
   {
      const auto delta = ImGui::GetIO().MouseDelta;
      _yaw -= delta.x * 0.015f;
      _pitch = std::clamp(_pitch + delta.y * 0.015f, -1.95f, 1.05f);
   }
   const bool reset = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
   if (reset)
   {
      _yaw = _pitch = 0;
   }
   if (_ball_pending || (_ball_texture && (dragging || reset)))
   {
      if (auto texture = _ball.poll(_yaw, _pitch))
      {
         _ball_texture = *texture;
         _ball_pending = false;
      }
   }
   auto* draw = ImGui::GetWindowDrawList();
   const auto pos = ImGui::GetItemRectMin();
   if (!_ball_texture)
   {
      draw->AddText(
         {pos.x, pos.y + size * 0.45f}, ImGui::GetColorU32(ImGuiCol_TextDisabled), _ball_pending ? "Rendering..." : "Unavailable"
      );
      return;
   }
   draw->AddImageRounded(
      static_cast<ImTextureID>(_ball_texture), pos, ImGui::GetItemRectMax(), {0, 1}, {1, 0}, IM_COL32_WHITE, theme::px(6.f)
   );
   if ((ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort) || dragging) && ImGui::BeginTooltip())
   {
      const float large = theme::px(280.f);
      ImGui::Image(static_cast<ImTextureID>(_ball_texture), {large, large}, {0, 1}, {1, 0});
      ImGui::TextDisabled("Drag to rotate. Double-click to reset.");
      ImGui::EndTooltip();
   }
}

void ModifyPanel::drawAddWear(EditorContext& context, SceneObject& object)
{
   if (ImGui::BeginCombo("##add_wear", ICON_FA_PLUS "  Add wear", ImGuiComboFlags_HeightLarge))
   {
      const auto options = [&](const char* heading, bool sets)
      {
         ImGui::SeparatorText(heading);
         for (const WearKind& kind : wear::kinds())
         {
            if (kind.is_set != sets)
            {
               continue;
            }
            if (ImGui::Selectable(kind.name))
            {
               constexpr auto unmeasured_size_mm = 50.0f;
               const auto box = context.scene_bounds ? context.scene_bounds->boundsOf(object.id) : std::nullopt;
               const auto size = box ? (box->max - box->min) : glm::vec3(unmeasured_size_mm);
               wear::add(object, kind, std::max({size.x, size.y, size.z}), WearOptions{}, context.library);
               _layer_index = static_cast<int>(object.material.size()) - 1;
               context.document.touch();
            }
            widgets::tooltip(kind.description);
         }
      };
      options("Several layers", true);
      options("One layer", false);
      ImGui::EndCombo();
   }
   widgets::tooltip(
      "Makes the shape look used: puts worn edges, scratches, dirt, streaks, dust or snow on top of its material. They are normal "
      "layers, sized to suit the shape; pick one in the list below to change its amount, size, unevenness and seed."
   );
}

void ModifyPanel::drawLineInside(EditorContext& context, SceneObject& object)
{
   const auto* spiral = context.library.find("growing_spiral");
   const auto* inside = context.library.find("inside");
   const auto* plain = context.library.find("basic");
   if ((spiral == nullptr) || (inside == nullptr) || (plain == nullptr))
   {
      return;
   }
   const auto wall = static_cast<std::size_t>(spiral->parameterIndex("wall"));
   const auto is_hollow_coil = [&](const NodeInstance& modifier)
   { return modifier.enabled && (modifier.type_id == spiral->id) && (modifier.values[wall].x > 0.0f); };
   if (std::ranges::none_of(object.modifiers, is_hollow_coil))
   {
      return;
   }
   if (ImGui::Button("Line the inside", {ImGui::CalcItemWidth(), 0.0f}))
   {
      MaterialLayer layer;
      layer.setLook(*plain, context.library);
      if (object.material.empty())
      {
         object.material.push_back(layer);
      }
      layer.mask = NodeInstance::fromType(*inside);
      object.material.push_back(std::move(layer));
      _layer_index = static_cast<int>(object.material.size()) - 1;
      context.document.touch();
   }
   widgets::tooltip(
      "Gives the inside of the hollow coil a material of its own, such as the pearl of a shell: adds a layer with the mask "
      "Inside. Pick its material below."
   );
}

void ModifyPanel::drawMaterial(EditorContext& context, SceneObject& object)
{
   ImGui::Spacing();
   std::vector<MaterialLayer>& layers = object.material;
   const auto materials = context.library.offered(NodeKind::Material);
   if (_layer_index >= static_cast<int>(layers.size()))
   {
      _layer_index = static_cast<int>(layers.size()) - 1;
   }

   // Adding a layer puts it above the selected one, like Add modifier does for modifiers.
   if (ImGui::BeginCombo("##add_layer", ICON_FA_PLUS "  Add layer", ImGuiComboFlags_HeightLarge))
   {
      _materials.prepareThumbnails(context);
      for (const NodeType* type : materials)
      {
         if (_materials.materialOption(*type))
         {
            MaterialLayer layer;
            layer.setLook(*type, context.library);
            const int index = layers.empty() ? 0 : (std::max(_layer_index, 0) + 1);
            if ((index > 0) && (context.library.find("edges") != nullptr))
            {
               // a new layer on top starts on the edges, the most common reason for a second layer
               layer.mask = NodeInstance::fromType(*context.library.find("edges"));
            }
            layers.insert(layers.begin() + index, std::move(layer));
            _layer_index = index;
            context.document.touch();
         }
      }
      ImGui::EndCombo();
   }
   widgets::tooltip(
      "Adds a material layer above the selected one. The bottom layer covers the whole shape; each layer above shows where its "
      "mask says, e.g. rust in the cavities or bare metal on the edges."
   );
   drawAddWear(context, object);
   drawLineInside(context, object);

   if (layers.empty())
   {
      // wrapped: the panel is often narrower than the sentence
      ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
      ImGui::TextWrapped("Default grey. Add a layer, or drag a material from the Materials panel onto the shape.");
      ImGui::PopStyleColor();
      return;
   }

   drawPreview(context, object);
   std::optional<int> remove_index;
   std::optional<std::pair<int, int>> reorder;
   for (int index = static_cast<int>(layers.size()) - 1; index >= 0; --index)
   {
      MaterialLayer& layer = layers[static_cast<std::size_t>(index)];
      ImGui::PushID(index);
      bool enabled = layer.look.enabled;
      if (ImGui::Checkbox("##on", &enabled))
      {
         layer.look.enabled = enabled;
         context.document.touch();
      }
      widgets::tooltip("Switch the layer off without removing it");
      ImGui::SameLine();
      const float buttons = ImGui::GetFrameHeight() * 3.0f + ImGui::GetStyle().ItemSpacing.x * 3.0f;
      if (ImGui::Selectable(
             layerLabel(context, layer, index == 0).c_str(), _layer_index == index, 0, {ImGui::GetContentRegionAvail().x - buttons, 0.0f}
          ))
      {
         _layer_index = index;
      }
      ImGui::SameLine();
      ImGui::BeginDisabled(index + 1 >= static_cast<int>(layers.size()));
      if (ImGui::SmallButton(ICON_FA_ARROW_UP))
      {
         reorder = std::pair{index, index + 1};
      }
      ImGui::EndDisabled();
      widgets::tooltip("Move up");
      ImGui::SameLine();
      ImGui::BeginDisabled(index == 0);
      if (ImGui::SmallButton(ICON_FA_ARROW_DOWN))
      {
         reorder = std::pair{index, index - 1};
      }
      ImGui::EndDisabled();
      widgets::tooltip("Move down");
      ImGui::SameLine();
      if (ImGui::SmallButton(ICON_FA_TRASH))
      {
         remove_index = index;
      }
      widgets::tooltip("Remove the layer");
      ImGui::PopID();
   }
   if (remove_index.has_value())
   {
      layers.erase(layers.begin() + *remove_index);
      _layer_index = std::min(_layer_index, static_cast<int>(layers.size()) - 1);
      context.document.touch();
      return;
   }
   if (reorder.has_value())
   {
      std::swap(layers[static_cast<std::size_t>(reorder->first)], layers[static_cast<std::size_t>(reorder->second)]);
      _layer_index = reorder->second;
      context.document.touch();
      return;
   }
   if (_layer_index < 0)
   {
      return;
   }

   MaterialLayer& layer = layers[static_cast<std::size_t>(_layer_index)];
   const bool is_base = (_layer_index == 0);
   ImGui::Spacing();
   widgets::rowLabel("Material");
   const NodeType* look_type = context.library.find(layer.look.type_id);
   if (ImGui::BeginCombo("##look", (look_type != nullptr) ? look_type->name.c_str() : layer.look.type_id.c_str()))
   {
      _materials.prepareThumbnails(context);
      for (const NodeType* type : materials)
      {
         if (_materials.materialOption(*type, type == look_type))
         {
            layer.setLook(*type, context.library);
            context.document.touch();
         }
      }
      ImGui::EndCombo();
   }
   drawValues(context, layer.look);
   drawLayerSpace(context, layer);
   auto& im = layer.image;
   if (ImGui::CollapsingHeader("Image texture"))
   {
      ImGui::PushID("image_mapping");
      std::optional<std::filesystem::path> picked;
      if (ImGui::Button(im.bytes ? "Replace image..." : "Load image..."))
      {
         picked = askForFileToOpen(FileKind::Image, image_texture_requester);
      }
      if (!picked)
      {
         picked = takeArrivedFile(image_texture_requester);
      }
      bool load = false;
      if (picked)
      {
         const auto path = picked->u8string();
         _image_path.assign(path.begin(), path.end());
         load = true;
      }
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
      // a typed path still works where no dialog program is installed
      load |= ImGui::InputTextWithHint("##texture", "PNG, JPEG or BMP path", &_image_path, ImGuiInputTextFlags_EnterReturnsTrue);
      ImGui::SameLine();
      load |= ImGui::Button("Load");
#endif
      if (load)
      {
         const auto path = pathFromUtf8(_image_path);
         std::ifstream file(path, std::ios::binary | std::ios::ate);
         const std::streamoff size = file.tellg();
         _image_error = "Cannot load image. Use PNG, JPEG or BMP up to 16 MiB and 16 megapixels.";
         if (size > 0 && size <= static_cast<std::streamoff>(ImageReference::max_bytes))
         {
            auto bytes = std::make_shared<std::string>(static_cast<size_t>(size), '\0');
            file.seekg(0);
            if (file.read(bytes->data(), size) && !decodePixels(*bytes).rgba.empty())
            {
               im.bytes = bytes;
               im.name = pathToUtf8(path.filename());
               _image_error.clear();
               context.document.touch();
            }
         }
      }
      if (!_image_error.empty())
      {
         ImGui::TextWrapped("%s", _image_error.c_str());
      }
      if (im.bytes)
      {
         ImGui::TextWrapped("%s", im.name.c_str());
         bool changed = ImGui::Combo("Projection", &im.projection, "Triplanar\0Front (XZ)\0Side (YZ)\0Top (XY)\0Surface (decal)\0");
         widgets::tooltip(
            "Surface (decal) places the picture on the surface like a sticker, by the shape's surface coordinates: give the "
            "shape a Surface Map (Box puts one part on each side) and turn Repeat off"
         );
         if (im.projection == image_projection_surface)
         {
            bool every_part = (im.part < 0);
            if (ImGui::Checkbox("On every part", &every_part))
            {
               im.part = every_part ? -1 : 0;
               changed = true;
            }
            widgets::tooltip("Off: only on one part, such as one side of a Box map or one limb of a Skeleton");
            if (!every_part)
            {
               changed |= ImGui::InputInt("Part", &im.part);
               im.part = std::max(im.part, 0);
               widgets::tooltip("Box map: 0 +X side, 1 -X, 2 +Y, 3 -Y, 4 top, 5 bottom. The surface checker shows the parts");
            }
         }
         changed |= ImGui::Checkbox("Repeat", &im.repeat);
         changed |= ImGui::DragFloat("Width (mm)", &im.width, 0.1f, 0.001f, 1000000.f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
         changed |= ImGui::DragFloat("Offset U (mm)", &im.x, 0.1f);
         changed |= ImGui::DragFloat("Offset V (mm)", &im.y, 0.1f);
         changed |= ImGui::DragFloat("Angle (deg)", &im.angle, 0.5f);
         changed |= ImGui::SliderFloat("Image opacity", &im.opacity, 0, 1);
         if (ImGui::Button("Remove texture"))
         {
            im = {};
            changed = true;
         }
         if (changed)
         {
            context.document.touch();
         }
      }
      ImGui::PopID();
   }
   drawBump(context, layer);
   if (is_base)
   {
      return;
   }

   ImGui::Spacing();
   widgets::rowLabel("Shows on");
   const NodeType* mask_type = context.library.find(layer.mask.type_id);
   if (ImGui::BeginCombo("##mask", (mask_type != nullptr) ? mask_type->name.c_str() : "Everywhere"))
   {
      if (ImGui::Selectable("Everywhere", layer.mask.type_id.empty()))
      {
         layer.mask = NodeInstance{};
         context.document.touch();
      }
      for (const NodeType* type : context.library.offered(NodeKind::Mask))
      {
         if (ImGui::Selectable(type->name.c_str(), type == mask_type))
         {
            layer.mask = NodeInstance::fromType(*type);
            context.document.touch();
         }
      }
      ImGui::EndCombo();
   }
   widgets::tooltip("Where this layer covers the layers below it");
   if (!layer.mask.type_id.empty())
   {
      drawValues(context, layer.mask);
      widgets::rowLabel("Invert");
      if (ImGui::Checkbox("##invert", &layer.invert_mask))
      {
         context.document.touch();
      }
      widgets::tooltip("Show the layer everywhere except where the mask is");
   }
   widgets::rowLabel("Amount");
   if (widgets::numberValue("##amount", &layer.amount, 1, amount_field))
   {
      context.document.touch();
   }
   widgets::tooltip("How strongly the layer covers what is below it");
}

void ModifyPanel::drawBump(EditorContext& context, MaterialLayer& layer)
{
   BumpMapping& bump = layer.bump;
   const NodeType* pattern_type = context.library.find(bump.pattern.type_id);
   const std::string heading = std::string("Bump: ") + ((pattern_type != nullptr) ? pattern_type->name : "None") + "###bump";
   if (!ImGui::CollapsingHeader(heading.c_str()))
   {
      return;
   }
   ImGui::PushID("bump");
   if (NodeInstance choice; drawPatternCombo(context, pattern_type, choice))
   {
      bump.pattern = choice;
   }
   widgets::tooltip(
      "A relief that shades the surface, like a bump map: the light catches its high parts and its low parts darken. "
      "The shape itself does not change, so outlines stay smooth and mesh exports leave it out."
   );
   if (!bump.empty())
   {
      drawValues(context, bump.pattern);
      if (widgets::lengthField("Strength", &bump.strength, 1, context.settings.display_unit, -100.0f, 100.0f))
      {
         context.document.touch();
      }
      widgets::tooltip("How high the relief stands; negative values turn it inside out");
      widgets::rowLabel("Shade");
      if (widgets::numberValue("##shade", &bump.shade, 1, amount_field))
      {
         context.document.touch();
      }
      widgets::tooltip("How much darker the low parts of the relief are, as in the gaps between stitches or at the roots of hair");
   }
   ImGui::PopID();
}

bool ModifyPanel::drawPatternCombo(EditorContext& context, const NodeType* current, NodeInstance& choice)
{
   bool picked = false;
   widgets::rowLabel("Pattern");
   if (ImGui::BeginCombo("##pattern", (current != nullptr) ? current->name.c_str() : "None"))
   {
      if (ImGui::Selectable("None", current == nullptr))
      {
         choice = NodeInstance{};
         picked = true;
      }
      for (const NodeType* type : context.library.offered(NodeKind::Pattern))
      {
         if (ImGui::Selectable(type->name.c_str(), type == current))
         {
            choice = NodeInstance::fromType(*type);
            picked = true;
         }
      }
      ImGui::EndCombo();
   }
   if (picked)
   {
      context.document.touch();
   }
   return picked;
}

void ModifyPanel::drawDisplacementPattern(EditorContext& context, NodeInstance& modifier)
{
   const NodeType* pattern_type = modifier.pattern.empty() ? nullptr : context.library.find(modifier.pattern.front().type_id);
   ImGui::PushID("pattern");
   if (NodeInstance choice; drawPatternCombo(context, pattern_type, choice))
   {
      modifier.pattern.clear();
      if (!choice.type_id.empty())
      {
         modifier.pattern.push_back(choice);
      }
   }
   widgets::tooltip("The relief the surface is moved by: the same patterns a material layer's bump uses");
   if (!modifier.pattern.empty())
   {
      drawValues(context, modifier.pattern.front());
   }
   ImGui::PopID();
}

void ModifyPanel::drawLayerSpace(EditorContext& context, MaterialLayer& layer)
{
   static constexpr std::pair<MaterialSpace, const char*> choices[] = {
      {MaterialSpace::Object, "Object"},
      {MaterialSpace::FollowModifiers, "Follow modifiers"},
      {MaterialSpace::World, "World"},
      {MaterialSpace::AlongSurface, "Along the surface"},
   };
   const char* current = choices[0].second;
   for (const auto& [space, label] : choices)
   {
      if (space == layer.space)
      {
         current = label;
      }
   }
   widgets::rowLabel("Space");
   if (ImGui::BeginCombo("##space", current))
   {
      for (const auto& [space, label] : choices)
      {
         if (ImGui::Selectable(label, space == layer.space))
         {
            layer.space = space;
            context.document.touch();
         }
      }
      ImGui::EndCombo();
   }
   widgets::tooltip(
      "Where the layer's pattern and mask are laid out:\n"
      "Object: on the shape as placed; stretching, twisting or bending it does not distort the pattern\n"
      "Follow modifiers: the pattern stretches and bends with the shape\n"
      "World: fixed in the scene; the shape moves through the pattern\n"
      "Along the surface: X runs round the shape and Y along it, so rings and stripes follow a coil or limb. For\n"
      "Growing Spiral, Sphere, Ellipsoid, Capsule, Cup, Skeleton and shapes with a Surface Map"
   );
}

void ModifyPanel::drawToolOptions(EditorContext& context)
{
   if ((context.extensions == nullptr) || context.active_tool.empty())
   {
      return;
   }
   const ViewportToolExtension* tool = context.extensions->findTool(context.active_tool);
   if (tool == nullptr)
   {
      return;
   }
   widgets::sectionHeading((tool->icon + "  " + tool->name).c_str());
   if (tool->draw_options)
   {
      tool->draw_options(context);
   }
   if (ImGui::Button(ICON_FA_XMARK "  Stop tool"))
   {
      context.active_tool.clear();
   }
   widgets::tooltip("Ends the tool and goes back to selecting (Esc or right-click in the viewport)");
   ImGui::Separator();
}

void ModifyPanel::drawStackProblem(EditorContext& context, const SceneObject& object)
{
   const std::string problem = stackProblem(object, context.library);
   if (problem.empty())
   {
      return;
   }
   ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::color(theme::colors().danger, problem_banner_alpha));
   ImGui::BeginChild("##stack_problem", {0, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().text_on_fill);
   ImGui::TextWrapped(ICON_FA_TRIANGLE_EXCLAMATION "  %s", problem.c_str());
   ImGui::PopStyleColor();
   ImGui::EndChild();
   ImGui::PopStyleColor();
}
