#include "editor/createpanel.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <string>
#include <utility>
#include <vector>

#include "editor/editoricons.h"
#include "editor/guidemarks.h"
#include "editor/modelingtools.h"
#include "editor/partpictures.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/valuecard.h"
#include "editor/widgets.h"

namespace
{
constexpr float tile_height_share = 0.95f;
constexpr float largest_icon_share = 0.7f;
constexpr float hover_outline_alpha = 0.6f;

std::string tooltipFor(const NodeType& type, bool drag_placement)
{
   std::string text =
      type.name +
      (drag_placement ? (type.creation.empty() ? "\n\nClick, then click in the viewport to place it"
                                               : "\n\nClick, then press and drag in the viewport; move and click for each "
                                                 "further size, as in 3ds Max")
                      : "\n\nClick: create it in the middle of the view; with Subtract, cut it through the selected object") +
      "\nDrag into the viewport: drop it there\nAlt+click: create as Subtract\nCtrl+click: create as Intersect";
   if (type.kind == NodeKind::Profile)
   {
      text +=
         "\n\nA 2D profile: it comes with an Extrude modifier, so it is a solid right away. \"Draw on\" above picks "
         "its plane; the Properties panel changes it later.";
   }
   if (type.pointListIndex() >= 0)
   {
      text += "\nDraw its shape point by point: Properties panel, Edit points.";
   }
   if (type.ballListIndex() >= 0)
   {
      text += "\nGrow it ball by ball, like ZSpheres: Properties panel, Edit balls.";
   }
   if (!type.parameters.empty())
   {
      text += "\n\nParameters:";
      for (const auto& parameter : type.parameters)
      {
         text += "\n  " + (parameter.label.empty() ? parameter.name : parameter.label);
      }
   }
   return text;
}

/// \param picture shown in place of the icon, 0 for none
bool tileButton(const char* id, const char* icon, const std::string& name, float width, const ImVec4& icon_color, unsigned int picture = 0)
{
   const ImVec2 min = ImGui::GetCursorScreenPos();
   const ImVec2 size{width, width * tile_height_share};
   const bool clicked = ImGui::InvisibleButton(id, size);
   const bool hovered = ImGui::IsItemHovered();
   const bool held = ImGui::IsItemActive();
   const ImVec4 fill = held ? theme::colors().field_active : (hovered ? theme::colors().field_hovered : theme::colors().raised_background);
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImVec2 max{min.x + size.x, min.y + size.y};
   draw->AddRectFilled(min, max, theme::color(fill), theme::px(widgets::tile_rounding));

   ImFont* font = theme::largeIconFont();
   const float icon_font_size = std::min(font->FontSize, largest_icon_share * width);
   const ImVec2 icon_size = font->CalcTextSizeA(icon_font_size, FLT_MAX, 0.0f, icon);
   const float text_height = ImGui::GetTextLineHeight();
   const float gap = ImGui::GetStyle().ItemInnerSpacing.y;
   const bool show_name = widgets::tileShowsName(width);
   const float text_top = show_name ? max.y - text_height - gap : max.y;
   if (picture != 0)
   {
      // the square picture in the middle, its background going on to both sides
      const float height = text_top - (show_name ? gap : 0.0f) - min.y;
      const float beside = 0.5f * (size.x / height - 1.0f);
      draw->AddImageRounded(
         static_cast<ImTextureID>(picture),
         min,
         {max.x, min.y + height},
         {-beside, 1},
         {1.0f + beside, 0},
         IM_COL32_WHITE,
         theme::px(widgets::tile_rounding),
         show_name ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll
      );
   }
   else
   {
      const float top = min.y + (text_top - min.y - icon_size.y) * 0.5f;
      draw->AddText(font, icon_font_size, {min.x + (size.x - icon_size.x) * 0.5f, top}, theme::color(icon_color), icon);
   }

   if (hovered)
   {
      draw->AddRect(min, max, theme::color(theme::colors().accent, hover_outline_alpha), theme::px(widgets::tile_rounding));
   }
   if (!show_name)
   {
      return clicked;
   }
   // Long names are shortened to fit the tile; the tooltip has the full name.
   std::string label = name;
   const float max_text = size.x - 2.0f * ImGui::GetStyle().FramePadding.x;
   while ((label.size() > 1) && (ImGui::CalcTextSize(label.c_str()).x > max_text))
   {
      label.pop_back();
   }
   if (label.size() < name.size())
   {
      label.back() = '.';
   }
   const float text_width = ImGui::CalcTextSize(label.c_str()).x;
   draw->AddText({min.x + (size.x - text_width) * 0.5f, text_top}, theme::color(theme::colors().text), label.c_str());
   return clicked;
}

// node types of one kind as the panel lists them: without the parts of assemblies (@hidden) and
// the ready-made parts, which the Parts panel shows
std::vector<const NodeType*> visibleTypes(const NodeLibrary& library, NodeKind kind)
{
   std::vector<const NodeType*> types = library.offered(kind);
   std::erase_if(types, [](const NodeType* type) { return !type->tags.empty(); });
   return types;
}
}  // namespace

BooleanMode CreatePanel::drawModeToggle(EditorContext& context)
{
   ImGui::AlignTextToFramePadding();
   ImGui::TextUnformatted("New shapes");
   ImGui::SameLine();
   ImGui::TextDisabled(ICON_FA_CIRCLE_INFO);
   widgets::tooltip(
      "How new shapes combine with what is already there.\nAlt+click a shape: Subtract once\nCtrl+click a shape: Intersect once"
   );
   if (const auto clicked = widgets::modeButtonRow(context.chosen_mode, "mode:"))
   {
      context.chosen_mode = *clicked;
   }

   // Holding Alt or Ctrl overrides the toggle for one click, as the tooltips say.
   const ImGuiIO& io = ImGui::GetIO();
   if (io.KeyAlt)
   {
      return BooleanMode::Subtract;
   }
   if (io.KeyCtrl)
   {
      return BooleanMode::Intersect;
   }
   return context.chosen_mode;
}

bool CreatePanel::primitiveButton(const NodeType& type, float width, bool armed, unsigned int picture)
{
   return tileButton(
      type.id.c_str(), editoricons::primitive(type.id), type.name, width, armed ? theme::colors().accent : theme::colors().text_dim, picture
   );
}

void CreatePanel::drawPlacementToggle()
{
   ImGui::AlignTextToFramePadding();
   ImGui::TextUnformatted("Place");
   for (const bool drag : {false, true})
   {
      const char* label = drag ? "By dragging" : "At centre";
      widgets::sameLineIfFits(widgets::buttonWidth(label), ImGui::GetStyle().ItemInnerSpacing.x);
      const bool active = (_drag_placement == drag);
      ImGui::PushStyleColor(ImGuiCol_Button, active ? theme::colors().accent : theme::colors().field_background);
      ImGui::PushStyleColor(ImGuiCol_Text, active ? theme::colors().text : theme::colors().text_dim);
      if (ImGui::Button(label))
      {
         _drag_placement = drag;
      }
      ImGui::PopStyleColor(2);
      widgets::tooltip(
         drag ? "Click a shape, then drag in the viewport: footprint first, then the height. Esc stops."
              : "Click a shape to create it at the centre of the view"
      );
   }
}

void CreatePanel::draw(EditorContext& context)
{
   if (!ImGui::Begin(panel_names::create, nullptr, widgets::tileWindowFlags()))
   {
      ImGui::End();
      return;
   }
   drawSectionChoice();
   const BooleanMode mode = (_section == Section::Lights) ? BooleanMode::Union : drawModeToggle(context);
   if (_section != Section::Lights)
   {
      drawPlacementToggle();
   }
   widgets::tileSizeRow(context.settings.tile_size);

   const float spacing = ImGui::GetStyle().ItemSpacing.x;
   const float available = ImGui::GetContentRegionAvail().x;
   const int columns = widgets::tileColumns(available, context.settings.tile_size);
   const float width = (available - spacing * static_cast<float>(columns - 1)) / static_cast<float>(columns);

   if (_section == Section::Lights)
   {
      drawLights(context, width, columns);
      ImGui::End();
      return;
   }
   if (_section == Section::Profiles)
   {
      profileplane::drawChoice("Draw on", context.profile_plane);
   }
   std::string category;
   bool first = true;
   int column = 0;
   const std::vector<const NodeType*> types =
      visibleTypes(context.library, (_section == Section::Profiles) ? NodeKind::Profile : NodeKind::Primitive);
   context.pictures->prepare(context.library, context.log, types);
   for (const NodeType* type : types)
   {
      if (first || (type->category != category))
      {
         first = false;
         category = type->category;
         widgets::sectionHeading(category.empty() ? "Other" : editoricons::categoryTitle(category).c_str());
         column = 0;
         // ready-made groups such as the Steam Deck come first in their section
         for (const Assembly* assembly : assemblies::inCategory(category))
         {
            if (column > 0)
            {
               ImGui::SameLine();
            }
            const std::string id = "##" + assembly->id;
            if (tileButton(id.c_str(), editoricons::primitive(assembly->id), assembly->name, width, theme::colors().text_dim))
            {
               scenecommands::createAssembly(context.document, context.library, *assembly, context.focus_point());
            }
            widgets::tooltip(assembly->description.c_str());
            column = (column + 1) % columns;
         }
      }
      if (column > 0)
      {
         ImGui::SameLine();
      }
      const bool armed = (context.active_tool == modelingtools::create_tool_id) && (context.create_type_id == type->id);
      if (primitiveButton(*type, width, armed, context.pictures->texture(type->id)))
      {
         if (_drag_placement)
         {
            context.create_type_id = type->id;
            context.create_mode = mode;
            context.active_tool = modelingtools::create_tool_id;
         }
         else
         {
            modelingtools::createByClick(context, *type, mode);
            valuecard::openForSelection(context);
         }
      }
      guidemarks::item("shape:" + type->id);
      if (mode == BooleanMode::Subtract)
      {
         // not before Subtract is on: the guide asks for that button first, and it is further up
         guidemarks::reveal("shape:" + type->id);
      }
      if (ImGui::BeginDragDropSource())
      {
         ImGui::SetDragDropPayload(create_payload, type->id.c_str(), type->id.size() + 1);
         context.create_mode = mode;
         ImGui::Text("%s  %s", editoricons::primitive(type->id), type->name.c_str());
         ImGui::EndDragDropSource();
      }
      widgets::tooltip(tooltipFor(*type, _drag_placement).c_str());
      column = (column + 1) % columns;
   }

   if (_section == Section::Shapes)
   {
      drawStructure(context, width);
   }
   if (ImGui::Button(ICON_FA_WAND_MAGIC_SPARKLES "  Make your own...", {-FLT_MIN, 0}))
   {
      context.creator_request = NodeKind::Primitive;
   }
   widgets::tooltip("Opens the Creator: start from a shape that exists and give it your own name, defaults and ranges");
   ImGui::End();
}

void CreatePanel::drawStructure(EditorContext& context, float width)
{
   widgets::sectionHeading("Structure");
   if (tileButton("##group", editoricons::group, "Group", width, theme::colors().text_dim))
   {
      scenecommands::createGroup(context.document, context.library);
   }
   widgets::tooltip("Empty group\n\nChildren of a group are combined first; the group then adds, subtracts or intersects as one object.");
   ImGui::SameLine();
   if (tileButton("##shadowbox", ICON_FA_CUBES_STACKED, "ShadowBox", width, theme::colors().text_dim))
   {
      scenecommands::createShadowBox(context.document, context.library, context.focus_point());
   }
   widgets::tooltip(
      "ShadowBox: a shape built from its front, side and top silhouettes, as in ZBrush\n\nA group of three Outline shapes, each "
      "extruded straight through and intersected with the others. Select the ShadowBox and pick a silhouette in the Properties "
      "panel to draw it in its view."
   );
}

void CreatePanel::drawLights(EditorContext& context, float width, int columns)
{
   // Lights are separate objects, as in 3ds Max: Select them in the Scene list, aim them with Rotate, and
   // change them in the Properties panel. A new one starts above the middle of the view and shines down.
   ImGui::Spacing();
   struct LightChoice
   {
      LightType type;
      const char* id;
      const char* icon;
      const char* name;
      const char* tip;
   };
   const LightChoice choices[] = {
      {LightType::Directional,
       "##sun",
       ICON_FA_SUN,
       "Sun",
       "Sun: parallel light from far away.\n\nIt shines along its own -Z axis: rotate it (E) to change the sun angle.\n"
       "Default: above the view, shining straight down."},
      {LightType::Point,
       "##omni",
       ICON_FA_LIGHTBULB,
       "Omni",
       "Omni: a lamp that shines in all directions.\n\nIt fades out at its range. Move it (W) to place it; no rotation needed."},
      {LightType::Spot,
       "##spot",
       ICON_FA_BULLSEYE,
       "Spot",
       "Spot: a cone of light, like a stage spot.\n\nIt shines along its own -Z axis. Rotate it (E) to aim it; set the cone in the "
       "Properties "
       "panel."},
   };
   const auto model = (context.scene_bounds != nullptr) ? context.scene_bounds->sceneBounds() : std::nullopt;
   const Bounds subject = model.value_or(Bounds{context.focus_point(), context.focus_point()});
   int light_column = 0;
   for (const auto& choice : choices)
   {
      if (light_column > 0)
      {
         ImGui::SameLine();
      }
      if (tileButton(choice.id, choice.icon, choice.name, width, theme::colors().warning))
      {
         scenecommands::createLight(context.document, choice.type, subject);
      }
      ImGui::PushID(choice.id);
      widgets::tooltip(choice.tip);
      guidemarks::item(std::string("light:") + choice.name);
      ImGui::PopID();
      light_column = (light_column + 1) % columns;
   }
   if (light_column > 0)
   {
      ImGui::SameLine();
   }
   if (tileButton("##sky", ICON_FA_CLOUD_SUN, "Sky", width, theme::colors().warning))
   {
      context.commands.post(Command::AddSky);
   }
   guidemarks::item("light:Sky");
   widgets::tooltip("Sky and sun: daylight for the whole scene\n\nIt is listed under Surroundings in the Scene list.");
}

void CreatePanel::drawSectionChoice()
{
   constexpr std::pair<Section, const char*> sections[] = {
      {Section::Shapes, "Shapes"}, {Section::Profiles, "2D profiles"}, {Section::Lights, "Lights"}
   };
   for (const auto& [section, name] : sections)
   {
      if (section != Section::Shapes)
      {
         widgets::sameLineIfFits(widgets::buttonWidth(name), ImGui::GetStyle().ItemInnerSpacing.x);
      }
      const bool active = (_section == section);
      ImGui::PushStyleColor(ImGuiCol_Button, active ? theme::colors().accent : theme::colors().field_background);
      ImGui::PushStyleColor(ImGuiCol_Text, active ? theme::colors().text : theme::colors().text_dim);
      if (ImGui::Button(name))
      {
         _section = section;
      }
      ImGui::PopStyleColor(2);
      guidemarks::item(std::string("section:") + name);
   }
   ImGui::Separator();
}
