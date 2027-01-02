#include "editor/finder.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <utility>

#include "core/stackrules.h"
#include "core/textmatch.h"
#include "editor/editorextensions.h"
#include "editor/editoricons.h"
#include "editor/howto.h"
#include "editor/modelingtools.h"
#include "editor/modifiericons.h"
#include "editor/partplacing.h"
#include "editor/scenecommands.h"
#include "editor/surfacemapediting.h"
#include "editor/theme.h"
#include "editor/valuecard.h"

namespace
{
const char* const popup_name = "##finder";
constexpr float box_width = 560.0f;
constexpr float distance_from_top = 110.0f;
constexpr int max_shown = 12;

void addModifier(EditorContext& context, const NodeType& type)
{
   SceneObject* object = context.document.scene().find(context.document.primary());
   if (object == nullptr)
   {
      return;
   }
   object->modifiers.push_back(NodeInstance::fromType(type));
   surfacemapediting::fitToObject(context, *object, object->modifiers.back());
   context.document.touch();
   context.properties_page = PropertiesPage::Modifiers;
}

void applyMaterial(EditorContext& context, const NodeType& type)
{
   for (const int id : scenecommands::topLevelSelection(context.document))
   {
      scenecommands::applyMaterial(context.document, context.library, id, type, false);
   }
   context.properties_page = PropertiesPage::Material;
}
}  // namespace

void Finder::show()
{
   _open_requested = true;
}

std::vector<Finder::Entry> Finder::collect(const EditorContext& context)
{
   std::vector<Entry> entries;
   for (const CommandInfo& info : allCommands())
   {
      if ((info.command == Command::ShowFinder) || ((info.command == Command::SaveAsPart) && (context.user_parts == nullptr)))
      {
         continue;
      }
      const bool enabled = (info.command != Command::SaveAsPart) || !context.document.selection().empty();
      const auto run = [command = info.command](EditorContext& target) { target.commands.post(command); };
      entries.push_back({info.label, info.icon, std::string(info.menu) + " menu", info.keywords, info.shortcut, enabled, run});
   }
   if (context.extensions != nullptr)
   {
      for (const ViewportToolExtension& tool : context.extensions->viewportTools())
      {
         if (!tool.started_by_panel)
         {
            const auto run = [id = tool.id](EditorContext& target) { target.active_tool = id; };
            entries.push_back({tool.name, tool.icon, "Tools menu", tool.tooltip, tool.shortcut, true, run});
         }
      }
      for (const MenuItemExtension& item : context.extensions->menuItems())
      {
         const auto slash = item.menu_path.find('/');
         const std::string name = (slash == std::string::npos) ? item.menu_path : item.menu_path.substr(slash + 1);
         const bool enabled = !item.is_enabled || item.is_enabled(context);
         entries.push_back({name, item.icon, item.menu_path.substr(0, slash) + " menu", item.tooltip, item.shortcut, enabled, item.run});
      }
   }
   for (const howto::Task& task : howto::tasks())
   {
      const auto run = [id = task.id](EditorContext& target) { target.how_to_request = id; };
      entries.push_back({"Show me: " + task.name, task.icon, "Help > Show me how", "how to guide " + task.keywords, "", true, run});
   }
   for (const NodeKind kind : {NodeKind::Primitive, NodeKind::Profile})
   {
      for (const NodeType* type : context.library.offered(kind))
      {
         std::string tags;
         for (const std::string& tag : type->tags)
         {
            tags += tag + " ";
         }
         const char* place = !type->tags.empty() ? "Parts panel" : "Create panel";
         const auto run = [id = type->id](EditorContext& target)
         {
            const NodeType& shape = *target.library.find(id);
            if (shape.tags.empty())
            {
               modelingtools::createByClick(target, shape, BooleanMode::Union);
               valuecard::openForSelection(target);
            }
            else
            {
               partplacing::click(target, shape, {});
            }
         };
         entries.push_back({type->name, editoricons::primitive(type->id), place, tags + "add create shape", "", true, run});
      }
   }
   const SceneObject* object = context.document.scene().find(context.document.primary());
   const bool is_shape = (object != nullptr) && (object->kind != SceneObject::Kind::Light);
   for (const NodeType* type : context.library.offered(NodeKind::Modifier))
   {
      const bool fits = is_shape && canInsertModifier(*object, context.library, *type, static_cast<int>(object->modifiers.size()));
      const auto run = [id = type->id](EditorContext& target) { addModifier(target, *target.library.find(id)); };
      entries.push_back({type->name, modifiericons::glyphOf(type), "Properties > Modifiers", "add modifier", "", fits, run});
   }
   for (const NodeType* type : context.library.offered(NodeKind::Material))
   {
      const auto run = [id = type->id](EditorContext& target) { applyMaterial(target, *target.library.find(id)); };
      entries.push_back({type->name, ICON_FA_PALETTE, "Materials panel", "material colour color", "", is_shape, run});
   }
   return entries;
}

std::vector<Finder::Entry> Finder::matches(const EditorContext& context) const
{
   std::vector<std::pair<int, Entry>> scored;
   for (Entry& entry : collect(context))
   {
      if (const auto score = textmatch::score(_search, entry.name, entry.keywords + " " + entry.place))
      {
         scored.emplace_back(*score, std::move(entry));
      }
   }
   std::ranges::stable_sort(scored, std::ranges::greater{}, &std::pair<int, Entry>::first);
   std::vector<Entry> result;
   for (auto& [score, entry] : scored)
   {
      if (result.size() < static_cast<std::size_t>(max_shown))
      {
         result.push_back(std::move(entry));
      }
   }
   return result;
}

void Finder::draw(EditorContext& context)
{
   if (std::exchange(_open_requested, false))
   {
      _search.clear();
      _picked = 0;
      ImGui::OpenPopup(popup_name);
   }
   const ImGuiViewport* main = ImGui::GetMainViewport();
   const float width = std::min(theme::px(box_width), main->WorkSize.x * 0.9f);
   ImGui::SetNextWindowPos({main->GetCenter().x, main->WorkPos.y + theme::px(distance_from_top)}, ImGuiCond_Always, {0.5f, 0.0f});
   ImGui::SetNextWindowSize({width, 0.0f});
   if (!ImGui::BeginPopup(popup_name))
   {
      return;
   }
   if (ImGui::IsWindowAppearing())
   {
      ImGui::SetKeyboardFocusHere();
   }
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::InputTextWithHint("##search", ICON_FA_MAGNIFYING_GLASS "  What do you want to do?", &_search))
   {
      _picked = 0;
   }
   const std::vector<Entry> found = matches(context);
   const int last = static_cast<int>(found.size()) - 1;
   _picked += ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? 1 : 0;
   _picked -= ImGui::IsKeyPressed(ImGuiKey_UpArrow) ? 1 : 0;
   _picked = std::clamp(_picked, 0, std::max(last, 0));
   const Entry* chosen = nullptr;
   for (int i = 0; i <= last; ++i)
   {
      const Entry& entry = found[static_cast<std::size_t>(i)];
      ImGui::PushID(i);
      ImGui::BeginDisabled(!entry.enabled);
      const float right = ImGui::GetContentRegionMax().x;
      if (ImGui::Selectable(editoricons::label(entry.icon.c_str(), entry.name).c_str(), i == _picked))
      {
         chosen = &entry;
      }
      const std::string note =
         entry.enabled ? (entry.place + (entry.shortcut.empty() ? "" : "   " + entry.shortcut)) : "select a shape first";
      ImGui::SameLine(right - ImGui::CalcTextSize(note.c_str()).x);
      ImGui::TextDisabled("%s", note.c_str());
      ImGui::EndDisabled();
      ImGui::PopID();
   }
   if (found.empty())
   {
      ImGui::TextDisabled("Nothing is called that. Try another word, such as hole, metal or print.");
   }
   else if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) && found[static_cast<std::size_t>(_picked)].enabled)
   {
      chosen = &found[static_cast<std::size_t>(_picked)];
   }
   if (chosen != nullptr)
   {
      ImGui::CloseCurrentPopup();
      chosen->run(context);
   }
   ImGui::EndPopup();
}
