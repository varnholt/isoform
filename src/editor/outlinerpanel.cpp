#include "editor/outlinerpanel.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cstring>
#include <string>

#include "editor/guidemarks.h"
#include "editor/materialspanel.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
const char* const object_payload = "SCENE_OBJECT";
constexpr float indent_width = 16.0f;
// Drops in the top or bottom quarter of a group row go before or after it, the middle goes into it.
constexpr float group_edge_share = 0.25f;
constexpr float insert_line_thickness = 2.0f;
constexpr float into_frame_rounding = 3.0f;
constexpr float unselected_highlight_alpha = 0.12f;

const char* lightIcon(const Light& light)
{
   switch (light.type)
   {
      case LightType::Directional:
         return ICON_FA_SUN;
      case LightType::Point:
         return ICON_FA_LIGHTBULB;
      case LightType::Spot:
         return ICON_FA_BULLSEYE;
   }
   return ICON_FA_LIGHTBULB;
}

bool isInside(const Scene& scene, int id, int ancestor_id)
{
   for (const SceneObject* parent = scenecommands::parentOf(scene, id); parent != nullptr;
        parent = scenecommands::parentOf(scene, parent->id))
   {
      if (parent->id == ancestor_id)
      {
         return true;
      }
   }
   return false;
}

std::string operationTooltip(const EditorContext& context, const SceneObject& object, bool is_base)
{
   if (is_base)
   {
      return "Base\nThe first visible object of its group. The objects below it are added to, subtracted from or "
             "intersected with it.";
   }
   const NodeType* operation = context.library.find(object.operation.type_id);
   const BooleanMode mode = scenecommands::operationMode(object, context.library);
   std::string text = widgets::modeName(mode);
   if (operation != nullptr)
   {
      text += " (" + operation->name + ")";
   }
   return text + "\nClick to switch: Add, Subtract, Intersect.";
}

std::string commandTooltip(Command command, const char* explanation)
{
   const CommandInfo& info = commandInfo(command);
   std::string text = info.label;
   if (info.shortcut[0] != 0)
   {
      text += std::string("  (") + info.shortcut + ")";
   }
   return text + "\n" + explanation;
}
}  // namespace

void OutlinerPanel::draw(EditorContext& context)
{
   if (!ImGui::Begin(panel_names::scene))
   {
      ImGui::End();
      return;
   }
   drawHeader(context);
   const Scene& scene = context.document.scene();
   if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyPressed(ImGuiKey_F2) && !ImGui::GetIO().WantTextInput)
   {
      if (const SceneObject* selected = scene.find(context.document.primary()))
      {
         startRename(*selected);
      }
   }

   // always in sight below the rows, except in a short panel, where they scroll along to leave the objects room
   constexpr float min_rows = 7.0f;
   const bool pinned = ImGui::GetContentRegionAvail().y >= (surroundingsHeight() + min_rows * ImGui::GetFrameHeight());
   ImGui::BeginChild("##rows", {0.0f, pinned ? -surroundingsHeight() : 0.0f});
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 0});
   followSelection(context);
   const auto& children = scene.root().children;
   for (std::size_t i = 0; i < children.size(); ++i)
   {
      drawObject(context, children[i], 0, scene.root().id, static_cast<int>(i));
   }
   ImGui::PopStyleVar();

   if (children.empty())
   {
      ImGui::Spacing();
      ImGui::TextDisabled("The scene is empty.\nCreate a shape in the Create panel.");
   }

   // The free space below the rows takes drops to the end of the scene and clicks that clear the selection.
   ImVec2 rest = ImGui::GetContentRegionAvail();
   rest.y -= pinned ? 0.0f : surroundingsHeight();
   ImGui::InvisibleButton("##below_rows", {std::max(rest.x, 1.0f), std::max(rest.y, ImGui::GetFrameHeight())});
   if (ImGui::IsItemClicked())
   {
      context.document.select(-1);
      context.surrounding.reset();
   }
   if (ImGui::BeginDragDropTarget())
   {
      if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(object_payload))
      {
         _pending_move = Move{*static_cast<const int*>(payload->Data), scene.root().id, static_cast<int>(children.size())};
      }
      ImGui::EndDragDropTarget();
   }
   if (!pinned)
   {
      drawSurroundings(context);
   }
   ImGui::EndChild();
   if (pinned)
   {
      drawSurroundings(context);
   }

   if (_pending_move.has_value())
   {
      scenecommands::moveObject(context.document, _pending_move->id, _pending_move->parent_id, _pending_move->index);
      _pending_move.reset();
   }
   guidemarks::window("panel:scene");
   ImGui::End();
}

void OutlinerPanel::followSelection(EditorContext& context)
{
   const int primary = context.document.primary();
   if (primary == _followed_id)
   {
      return;
   }
   _followed_id = primary;
   _scroll_to_id = primary;
   Scene& scene = context.document.scene();
   for (const SceneObject* group = scene.parentOf(primary); (group != nullptr) && (group->id != scene.root().id);
        group = scene.parentOf(group->id))
   {
      _collapsed.erase(group->id);
   }
}

float OutlinerPanel::surroundingsHeight()
{
   constexpr float rows = 3.0f;
   return rows * ImGui::GetFrameHeight() + ImGui::GetTextLineHeight() + 5.0f * ImGui::GetStyle().ItemSpacing.y;
}

void OutlinerPanel::drawSurroundings(EditorContext& context)
{
   struct Row
   {
      Surrounding what;
      const char* icon;
      const char* name;
      bool* shown;  //!< its switch in the scene; the final picture has none
      const char* tip;
   };
   PictureLook& picture = context.document.scene().picture;
   const Row rows[] = {
      {Surrounding::Sky,
       ICON_FA_CLOUD_SUN,
       "Sky and sun",
       &picture.sky.enabled,
       "Lights the whole scene from outside, in place of the studio"},
      {Surrounding::Water, ICON_FA_WATER, "Water", &picture.water.enabled, "Fills the scene with water up to a level"},
      {Surrounding::Picture, ICON_FA_CAMERA, "Final picture", nullptr, "How finished, path traced pictures are cleaned up"},
   };
   ImGui::SeparatorText("Surroundings");
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 0});
   const float height = ImGui::GetFrameHeight();
   for (const Row& row : rows)
   {
      ImGui::PushID(row.name);
      const ImVec2 start = ImGui::GetCursorScreenPos();
      const bool picked = (context.document.primary() == -1) && (context.surrounding == row.what);
      if (ImGui::Selectable("##surrounding", picked, ImGuiSelectableFlags_AllowOverlap, {0, height}))
      {
         context.document.select(-1);
         context.surrounding = row.what;
      }
      widgets::tooltip(row.tip);
      ImGui::SetCursorScreenPos({start.x + height, start.y});
      const bool shown = (row.shown == nullptr) || *row.shown;
      if (row.shown == nullptr)
      {
         ImGui::Dummy({height, height});
      }
      else
      {
         ImGui::PushStyleColor(ImGuiCol_Button, {0, 0, 0, 0});
         ImGui::PushStyleColor(ImGuiCol_Text, shown ? theme::colors().text_dim : theme::colors().text_faint);
         if (ImGui::Button(shown ? ICON_FA_EYE : ICON_FA_EYE_SLASH, {height, height}))
         {
            *row.shown = !shown;
            context.document.touch();
            context.document.select(-1);
            context.surrounding = row.what;
         }
         ImGui::PopStyleColor(2);
         widgets::tooltip(shown ? "On: click to take it out of the scene" : "Off: click to add it to the scene");
      }
      ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(shown ? theme::colors().text : theme::colors().text_faint, "%s  %s", row.icon, row.name);
      ImGui::SetCursorScreenPos({start.x, start.y + height});
      ImGui::Dummy({0, 0});
      ImGui::PopID();
   }
   ImGui::PopStyleVar();
}

void OutlinerPanel::drawHeader(EditorContext& context)
{
   const bool has_selection = !context.document.selection().empty();
   const SceneObject* primary = context.document.scene().find(context.document.primary());
   const bool group_selected = (primary != nullptr) && (primary->kind == SceneObject::Kind::Group);

   if (ImGui::Button(ICON_FA_FOLDER_PLUS))
   {
      scenecommands::createGroup(context.document, context.library);
   }
   widgets::tooltip("New empty group\nGoes after the selected shape, or into the selected group.");

   struct HeaderButton
   {
      Command command;
      bool enabled;
      const char* explanation;
   };
   const HeaderButton buttons[] = {
      {Command::Group, has_selection, "Puts the selected objects into a new group, which combines as one object."},
      {Command::Ungroup, group_selected, "Replaces the selected group by its children."},
      {Command::Duplicate, has_selection, "Copies the selected objects next to the originals."},
      {Command::Delete, has_selection, "Removes the selected objects."},
   };
   for (const auto& button : buttons)
   {
      ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
      ImGui::BeginDisabled(!button.enabled);
      if (ImGui::Button(commandInfo(button.command).icon))
      {
         context.commands.post(button.command);
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
      {
         ImGui::SetTooltip("%s", commandTooltip(button.command, button.explanation).c_str());
      }
   }
   ImGui::Separator();
}

void OutlinerPanel::drawObject(EditorContext& context, const SceneObject& object, int depth, int parent_id, int index)
{
   ImGui::PushID(object.id);
   const float row_height = ImGui::GetFrameHeight();
   const float indent = theme::px(indent_width) * static_cast<float>(depth);
   const ImVec2 row_start = ImGui::GetCursorScreenPos();
   const bool selected = context.document.isSelected(object.id);

   const bool is_primary = selected && (object.id == context.document.primary());
   const ImVec4& accent = theme::colors().accent;
   ImGui::PushStyleColor(
      ImGuiCol_Header, is_primary ? theme::colors().accent_soft : ImVec4{accent.x, accent.y, accent.z, unselected_highlight_alpha}
   );
   ImGui::Selectable("##row", selected, ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick, {0, row_height});
   ImGui::PopStyleColor();
   if (object.id == _scroll_to_id)
   {
      _scroll_to_id = -1;
      if (!ImGui::IsItemVisible())
      {
         ImGui::SetScrollHereY(0.5f);
      }
   }
   if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
   {
      if (ImGui::GetIO().KeyCtrl)
      {
         context.document.toggleSelected(object.id);
      }
      else
      {
         context.document.select(object.id);
      }
      if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
      {
         startRename(object);
      }
   }
   if (ImGui::IsItemHovered())
   {
      context.hint =
         "Ctrl+click: add to selection | Drag: reorder, drop on the middle of a group to put it inside | Double-click or F2: rename";
   }
   if (ImGui::BeginDragDropSource())
   {
      ImGui::SetDragDropPayload(object_payload, &object.id, sizeof(object.id));
      const char* icon = (object.kind == SceneObject::Kind::Group)    ? ICON_FA_FOLDER
                         : (object.kind == SceneObject::Kind::Light)  ? lightIcon(object.light)
                         : (object.kind == SceneObject::Kind::Volume) ? ICON_FA_HAND_DOTS
                                                                      : ICON_FA_CUBE;
      ImGui::Text("%s %s", icon, object.name.c_str());
      ImGui::EndDragDropSource();
   }
   dropTarget(context, object, parent_id, index, indent);
   contextMenu(context, object);

   ImGui::SetCursorScreenPos({row_start.x + indent, row_start.y});
   drawRowContents(context, object, row_height);
   ImGui::SetCursorScreenPos({row_start.x, row_start.y + row_height});
   ImGui::Dummy({0, 0});

   if ((object.kind == SceneObject::Kind::Group) && !_collapsed.contains(object.id))
   {
      for (std::size_t i = 0; i < object.children.size(); ++i)
      {
         drawObject(context, object.children[i], depth + 1, object.id, static_cast<int>(i));
      }
   }
   ImGui::PopID();
}

void OutlinerPanel::drawRowContents(EditorContext& context, const SceneObject& object, float row_height)
{
   Scene& scene = context.document.scene();
   const bool is_group = (object.kind == SceneObject::Kind::Group);
   const float icon_width = row_height;
   ImGui::PushStyleColor(ImGuiCol_Button, {0, 0, 0, 0});
   ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0, ImGui::GetStyle().FramePadding.y});

   if (is_group)
   {
      const bool collapsed = _collapsed.contains(object.id);
      if (ImGui::Button(collapsed ? ICON_FA_CARET_RIGHT : ICON_FA_CARET_DOWN, {icon_width, row_height}))
      {
         if (collapsed)
         {
            _collapsed.erase(object.id);
         }
         else
         {
            _collapsed.insert(object.id);
         }
      }
      widgets::tooltip(collapsed ? "Show the group's children" : "Hide the group's children");
   }
   else
   {
      ImGui::Dummy({icon_width, row_height});
   }
   ImGui::SameLine(0, 0);

   ImGui::PushStyleColor(ImGuiCol_Text, object.visible ? theme::colors().text_dim : theme::colors().text_faint);
   if (ImGui::Button(object.visible ? ICON_FA_EYE : ICON_FA_EYE_SLASH, {icon_width, row_height}))
   {
      scene.find(object.id)->visible = !object.visible;
      context.document.touch();
   }
   ImGui::PopStyleColor();
   widgets::tooltip(object.visible ? "Visible: click to hide" : "Hidden: click to show");
   ImGui::SameLine(0, 0);

   const bool is_light = (object.kind == SceneObject::Kind::Light);
   if (is_light)
   {
      // A light does not combine with the shapes around it, so it has no operation badge: keep its column free.
      ImGui::Dummy({theme::px(16.0f), ImGui::GetFrameHeight()});
   }
   else
   {
      const bool is_base = scenecommands::isBase(scene, object.id);
      const BooleanMode mode = scenecommands::operationMode(object, context.library);
      if (widgets::operationBadge("##operation", mode, is_base) && !is_base)
      {
         scenecommands::setOperationMode(*scene.find(object.id), context.library, scenecommands::nextMode(mode));
         context.document.touch();
      }
      widgets::tooltip(operationTooltip(context, object, is_base).c_str());
   }
   ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);

   const char* icon = is_group                                     ? (_collapsed.contains(object.id) ? ICON_FA_FOLDER : ICON_FA_FOLDER_OPEN)
                      : is_light                                   ? lightIcon(object.light)
                      : (object.kind == SceneObject::Kind::Volume) ? ICON_FA_HAND_DOTS
                                                                   : ICON_FA_CUBE;
   ImGui::AlignTextToFramePadding();
   ImGui::PushStyleColor(ImGuiCol_Text, (is_group || is_light) ? theme::colors().warning : theme::colors().text_dim);
   ImGui::TextUnformatted(icon);
   ImGui::PopStyleColor();
   ImGui::SameLine();

   if (_renaming_id == object.id)
   {
      drawRename(context, object);
   }
   else
   {
      ImGui::PushStyleColor(ImGuiCol_Text, object.visible ? theme::colors().text : theme::colors().text_faint);
      ImGui::TextUnformatted(object.name.c_str());
      ImGui::PopStyleColor();
      if (is_group)
      {
         ImGui::SameLine();
         ImGui::TextDisabled("(%d)", static_cast<int>(object.children.size()));
      }
   }
   ImGui::PopStyleVar();
   ImGui::PopStyleColor();
}

void OutlinerPanel::dropTarget(EditorContext& context, const SceneObject& object, int parent_id, int index, float indent)
{
   if (!ImGui::BeginDragDropTarget())
   {
      return;
   }
   if (acceptMaterialDrop(context, object.id, true))
   {
      ImGui::EndDragDropTarget();
      return;
   }
   const ImGuiPayload* payload =
      ImGui::AcceptDragDropPayload(object_payload, ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
   if (payload != nullptr)
   {
      enum class Zone
      {
         Before,
         Into,
         After,
      };
      const int dragged = *static_cast<const int*>(payload->Data);
      const Scene& scene = context.document.scene();
      const ImVec2 min = ImGui::GetItemRectMin();
      const ImVec2 max = ImGui::GetItemRectMax();
      const float share = (ImGui::GetMousePos().y - min.y) / std::max(max.y - min.y, 1.0f);
      const bool is_group = (object.kind == SceneObject::Kind::Group);

      Zone zone = (share < 0.5f) ? Zone::Before : Zone::After;
      if (is_group && (share >= group_edge_share) && (share <= 1.0f - group_edge_share))
      {
         zone = Zone::Into;
      }
      Move move{dragged, parent_id, (zone == Zone::After) ? index + 1 : index};
      if (zone == Zone::Into)
      {
         move = {dragged, object.id, static_cast<int>(object.children.size())};
      }

      // An object cannot go into itself or into one of its own groups.
      const bool allowed = (dragged != object.id) && (move.parent_id != dragged) && !isInside(scene, move.parent_id, dragged);
      ImDrawList* draw = ImGui::GetWindowDrawList();
      const ImU32 color = theme::color(allowed ? theme::colors().accent : theme::colors().danger);
      const float thickness = theme::px(insert_line_thickness);
      if (zone == Zone::Into)
      {
         draw->AddRect(min, max, color, theme::px(into_frame_rounding), 0, thickness);
      }
      else
      {
         const float y = (zone == Zone::Before) ? min.y : max.y;
         draw->AddLine({min.x + indent, y}, {max.x, y}, color, thickness);
         draw->AddCircleFilled({min.x + indent, y}, thickness * 2.0f, color);
      }
      if (payload->IsDelivery() && allowed)
      {
         _pending_move = move;
      }
   }
   ImGui::EndDragDropTarget();
}

void OutlinerPanel::contextMenu(EditorContext& context, const SceneObject& object)
{
   if (!ImGui::BeginPopupContextItem("##row_menu"))
   {
      return;
   }
   if (!context.document.isSelected(object.id))
   {
      context.document.select(object.id);
   }
   ImGui::TextDisabled("%s", object.name.c_str());
   ImGui::Separator();
   if (ImGui::MenuItem(ICON_FA_PEN "  Rename", "F2"))
   {
      startRename(object);
   }
   for (const Command command : {Command::Group, Command::Ungroup, Command::Duplicate, Command::SaveAsPart, Command::Delete})
   {
      if (((command == Command::Ungroup) && (object.kind != SceneObject::Kind::Group)) ||
          ((command == Command::SaveAsPart) && ((context.user_parts == nullptr) || !hasVisibleGeometry(object))))
      {
         continue;
      }
      const CommandInfo& info = commandInfo(command);
      const std::string label = std::string(info.icon) + "  " + info.label;
      if (ImGui::MenuItem(label.c_str(), info.shortcut))
      {
         context.commands.post(command);
      }
   }
   if (object.kind == SceneObject::Kind::Light)
   {
      ImGui::EndPopup();
      return;
   }
   ImGui::Separator();
   const BooleanMode current = scenecommands::operationMode(object, context.library);
   for (const BooleanMode mode : {BooleanMode::Union, BooleanMode::Subtract, BooleanMode::Intersect})
   {
      ImGui::PushStyleColor(ImGuiCol_Text, widgets::modeColor(mode));
      const std::string label = std::string("Set ") + widgets::modeName(mode);
      if (ImGui::MenuItem(label.c_str(), nullptr, current == mode))
      {
         Scene& scene = context.document.scene();
         for (const int id : context.document.selection())
         {
            if (SceneObject* selected = scene.find(id))
            {
               scenecommands::setOperationMode(*selected, context.library, mode);
            }
         }
         context.document.touch();
      }
      ImGui::PopStyleColor();
   }
   ImGui::EndPopup();
}

void OutlinerPanel::startRename(const SceneObject& object)
{
   _renaming_id = object.id;
   _focus_rename = true;
   _rename_buffer.fill(0);
   std::strncpy(_rename_buffer.data(), object.name.c_str(), _rename_buffer.size() - 1);
}

void OutlinerPanel::drawRename(EditorContext& context, const SceneObject& object)
{
   if (_focus_rename)
   {
      ImGui::SetKeyboardFocusHere();
      _focus_rename = false;
   }
   ImGui::SetNextItemWidth(-1);
   const bool confirmed = ImGui::InputText(
      "##rename", _rename_buffer.data(), _rename_buffer.size(), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll
   );
   if (ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      _renaming_id = -1;
      return;
   }
   if (confirmed || ImGui::IsItemDeactivated())
   {
      const std::string name(_rename_buffer.data());
      SceneObject* target = context.document.scene().find(object.id);
      if ((target != nullptr) && !name.empty() && (name != target->name))
      {
         target->name = name;
         context.document.touch();
      }
      _renaming_id = -1;
   }
}
