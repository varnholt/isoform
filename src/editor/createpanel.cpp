#include "editor/createpanel.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <map>
#include <string>
#include <vector>

#include "editor/modelingtools.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float button_height = 58.0f;
constexpr float icon_scale = 1.45f;
constexpr float active_mode_alpha = 0.35f;
constexpr float hover_outline_alpha = 0.6f;

// Icons for the built-in primitives; user nodes and unknown ids get a generic shape icon.
const char* iconFor(const std::string& id)
{
   static const std::map<std::string, const char*> icons{
      {"box", ICON_FA_CUBE},
      {"cone", ICON_FA_CARET_UP},
      {"sphere", ICON_FA_CIRCLE},
      {"cylinder", ICON_FA_DATABASE},
      {"tube", ICON_FA_RING},
      {"torus", ICON_FA_LIFE_RING},
      {"pyramid", ICON_FA_MOUND},
      {"octahedron", ICON_FA_DIAMOND},
      {"chamfer_box", ICON_FA_BOX},
      {"chamfer_cyl", ICON_FA_DRUM},
      {"oil_tank", ICON_FA_CAPSULES},
      {"capsule", ICON_FA_PILLS},
      {"spindle", ICON_FA_GEM},
      {"l_ext", ICON_FA_RULER_COMBINED},
      {"gengon", ICON_FA_HEXAGON_NODES},
      {"c_ext", ICON_FA_MAGNET},
      {"ellipsoid", ICON_FA_EGG},
      {"half_space", ICON_FA_SCISSORS},
      {"link", ICON_FA_LINK},
      {"arc", ICON_FA_CIRCLE_NOTCH},
      {"outline", ICON_FA_DRAW_POLYGON},
      {"text", ICON_FA_FONT},
      {"skeleton", ICON_FA_CIRCLE_NODES},
   };
   const auto it = icons.find(id);
   return (it != icons.end()) ? it->second : ICON_FA_SHAPES;
}

std::string tooltipFor(const NodeType& type, bool drag_placement)
{
   std::string text = type.name +
                      (drag_placement ? (type.creation.empty() ? "\n\nClick, then click in the viewport to place it"
                                                               : "\n\nClick, then press and drag in the viewport; move and click for each "
                                                                 "further size, as in 3ds Max")
                                      : "\n\nClick: create it at the focus point (view centre)") +
                      "\nDrag into the viewport: drop it there\nAlt+click: create as Subtract\nCtrl+click: create as Intersect";
   if (type.kind == NodeKind::Profile)
   {
      text +=
         "\n\nA 2D profile: it comes with an Extrude modifier, so it is a solid right away. \"Draw on\" above picks "
         "its plane; the Modify panel changes it later.";
   }
   if (type.pointListIndex() >= 0)
   {
      text += "\nDraw its shape point by point: Modify panel, Edit points.";
   }
   if (type.ballListIndex() >= 0)
   {
      text += "\nGrow it ball by ball, like ZSpheres: Modify panel, Edit balls.";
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

bool tileButton(const char* id, const char* icon, const std::string& name, float width, const ImVec4& icon_color)
{
   const ImVec2 min = ImGui::GetCursorScreenPos();
   const ImVec2 size{width, theme::px(button_height)};
   const bool clicked = ImGui::InvisibleButton(id, size);
   const bool hovered = ImGui::IsItemHovered();
   const bool held = ImGui::IsItemActive();
   const ImVec4 fill = held ? theme::field_active : (hovered ? theme::field_hovered : theme::raised_background);
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImVec2 max{min.x + size.x, min.y + size.y};
   draw->AddRectFilled(min, max, theme::color(fill), theme::px(widgets::tile_rounding));
   if (hovered)
   {
      draw->AddRect(min, max, theme::color(theme::accent, hover_outline_alpha), theme::px(widgets::tile_rounding));
   }

   ImFont* font = ImGui::GetFont();
   const float icon_font_size = ImGui::GetFontSize() * icon_scale;
   const ImVec2 icon_size = font->CalcTextSizeA(icon_font_size, FLT_MAX, 0.0f, icon);
   const float text_height = ImGui::GetTextLineHeight();
   const float gap = ImGui::GetStyle().ItemInnerSpacing.y;
   const float top = min.y + (size.y - icon_size.y - gap - text_height) * 0.5f;
   draw->AddText(font, icon_font_size, {min.x + (size.x - icon_size.x) * 0.5f, top}, theme::color(icon_color), icon);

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
   draw->AddText({min.x + (size.x - text_width) * 0.5f, top + icon_size.y + gap}, theme::color(theme::text), label.c_str());
   return clicked;
}
}  // namespace

BooleanMode CreatePanel::drawModeToggle()
{
   ImGui::AlignTextToFramePadding();
   ImGui::TextUnformatted("Mode");
   for (const BooleanMode mode : {BooleanMode::Union, BooleanMode::Subtract, BooleanMode::Intersect})
   {
      ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
      const bool active = (_create_mode == mode);
      const ImVec4 tint = widgets::modeColor(mode);
      ImGui::PushStyleColor(ImGuiCol_Button, active ? ImVec4{tint.x, tint.y, tint.z, active_mode_alpha} : theme::field_background);
      ImGui::PushStyleColor(ImGuiCol_Text, active ? theme::text : theme::text_dim);
      if (ImGui::Button(widgets::modeName(mode)))
      {
         _create_mode = mode;
      }
      ImGui::PopStyleColor(2);
   }
   ImGui::SameLine();
   ImGui::TextDisabled(ICON_FA_CIRCLE_INFO);
   widgets::tooltip(
      "How new shapes combine with what is already there.\nAlt+click a shape: Subtract once\nCtrl+click a shape: Intersect once"
   );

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
   return _create_mode;
}

bool CreatePanel::primitiveButton(const NodeType& type, float width, bool armed)
{
   return tileButton(type.id.c_str(), iconFor(type.id), type.name, width, armed ? theme::accent : theme::text_dim);
}

void CreatePanel::drawPlacementToggle()
{
   ImGui::AlignTextToFramePadding();
   ImGui::TextUnformatted("Place");
   for (const bool drag : {false, true})
   {
      ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
      const bool active = (_drag_placement == drag);
      ImGui::PushStyleColor(ImGuiCol_Button, active ? theme::accent : theme::field_background);
      ImGui::PushStyleColor(ImGuiCol_Text, active ? theme::text : theme::text_dim);
      if (ImGui::Button(drag ? "By dragging" : "At centre"))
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
   if (!ImGui::Begin(panel_names::create))
   {
      ImGui::End();
      return;
   }
   const BooleanMode mode = drawModeToggle();
   drawPlacementToggle();

   const float spacing = ImGui::GetStyle().ItemSpacing.x;
   const float available = ImGui::GetContentRegionAvail().x;
   const int columns = widgets::tileColumns(available);
   const float width = (available - spacing * static_cast<float>(columns - 1)) / static_cast<float>(columns);

   std::string category;
   bool first = true;
   int column = 0;
   std::vector<const NodeType*> types = context.library.ofKind(NodeKind::Primitive);
   const std::vector<const NodeType*> profiles = context.library.ofKind(NodeKind::Profile);
   const std::size_t primitive_count = types.size();
   types.insert(types.end(), profiles.begin(), profiles.end());
   for (std::size_t i = 0; i < types.size(); ++i)
   {
      const NodeType* type = types[i];
      if (i == primitive_count)
      {
         // Profiles get their own section, so it is clear they start flat and become solid through the stack.
         widgets::sectionHeading("2D Profiles");
         profileplane::drawChoice("Draw on", context.profile_plane);
         category = type->category;
         first = false;
         column = 0;
      }
      if (first || (type->category != category))
      {
         first = false;
         category = type->category;
         widgets::sectionHeading(category.empty() ? "Other" : category.c_str());
         column = 0;
      }
      if (column > 0)
      {
         ImGui::SameLine();
      }
      const bool armed = (context.active_tool == modelingtools::create_tool_id) && (context.create_type_id == type->id);
      if (primitiveButton(*type, width, armed))
      {
         if (_drag_placement)
         {
            context.create_type_id = type->id;
            context.create_mode = mode;
            context.active_tool = modelingtools::create_tool_id;
         }
         else
         {
            modelingtools::createObject(context, *type, mode, context.focus_point());
         }
      }
      if (ImGui::BeginDragDropSource())
      {
         ImGui::SetDragDropPayload(create_payload, type->id.c_str(), type->id.size() + 1);
         context.create_mode = mode;
         ImGui::Text("%s  %s", iconFor(type->id), type->name.c_str());
         ImGui::EndDragDropSource();
      }
      widgets::tooltip(tooltipFor(*type, _drag_placement).c_str());
      column = (column + 1) % columns;
   }

   widgets::sectionHeading("Structure");
   if (tileButton("##group", ICON_FA_FOLDER, "Group", width, theme::text_dim))
   {
      scenecommands::createGroup(context.document, context.library);
   }
   widgets::tooltip("Empty group\n\nChildren of a group are combined first; the group then adds, subtracts or intersects as one object.");
   ImGui::SameLine();
   if (tileButton("##shadowbox", ICON_FA_CUBES_STACKED, "ShadowBox", width, theme::text_dim))
   {
      scenecommands::createShadowBox(context.document, context.library, context.focus_point());
   }
   widgets::tooltip(
      "ShadowBox: a shape built from its front, side and top silhouettes, as in ZBrush\n\nA group of three Outline shapes, each "
      "extruded straight through and intersected with the others. Select the ShadowBox and pick a silhouette in the Modify "
      "panel to draw it in its view."
   );

   // Lights are separate objects, as in 3ds Max: Select them in the Scene list, aim them with Rotate, and
   // change them in the Modify panel. A new one starts above the middle of the view and shines down.
   widgets::sectionHeading("Lights");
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
       "Sun: parallel light from far away.\n\nIt shines along its own -Z axis: rot it (E) to change the sun angle.\n"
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
       "Spot: a cone of light, like a stage spot.\n\nIt shines along its own -Z axis. Rotate it (E) to aim it; set the cone in the Modify "
       "panel."},
   };
   int light_column = 0;
   for (const auto& choice : choices)
   {
      if (light_column > 0)
      {
         ImGui::SameLine();
      }
      if (tileButton(choice.id, choice.icon, choice.name, width, theme::warning))
      {
         scenecommands::createLight(context.document, choice.type, context.focus_point());
      }
      ImGui::PushID(choice.id);
      widgets::tooltip(choice.tip);
      ImGui::PopID();
      light_column = (light_column + 1) % columns;
   }
   ImGui::End();
}
