#include "editor/userpartdialog.h"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <expected>

#include "editor/scenecommands.h"
#include "editor/theme.h"

namespace
{
constexpr const char* popup = "My Parts###part_dialog";
constexpr float dialog_width = 360.0f;  // unscaled pixels

std::expected<SceneObject, std::string> selectedPart(const EditorContext& context)
{
   const auto ids = scenecommands::topLevelSelection(context.document);
   const auto& scene = context.document.scene();
   const auto pivot =
      userparts::pivotOf(scene, ids, [&](int id) { return context.scene_bounds ? context.scene_bounds->boundsOf(id) : std::nullopt; });
   return userparts::fromScene(scene, ids, pivot, context.library);
}

const char* actionName(PartRequest::Action action)
{
   switch (action)
   {
      case PartRequest::Action::Rename:
         return "Rename";
      case PartRequest::Action::Replace:
         return "Replace";
      case PartRequest::Action::Delete:
         return "Delete";
      case PartRequest::Action::Save:
         break;
   }
   return "Save";
}
}  // namespace

std::string UserPartDialog::run(EditorContext& context, const PartRequest& request)
{
   auto& parts = *context.user_parts;
   using Action = PartRequest::Action;
   if (request.action == Action::Rename)
   {
      return parts.rename(request.part_id, _name, context.library);
   }
   if (request.action == Action::Delete)
   {
      auto problem = parts.remove(request.part_id);
      if (problem.empty())
      {
         std::erase(context.settings.favourite_parts, request.part_id);
         std::erase(context.settings.recent_parts, request.part_id);
      }
      return problem;
   }
   auto object = selectedPart(context);
   if (!object)
   {
      return object.error();
   }
   if (request.action == Action::Replace)
   {
      return parts.replace(request.part_id, std::move(*object), context.library);
   }
   const auto id = parts.add(_name, std::move(*object), context.library);
   if (!id)
   {
      return id.error();
   }
   context.show_own_parts = true;
   return {};
}

void UserPartDialog::draw(EditorContext& context)
{
   if (!context.part_request || (context.user_parts == nullptr))
   {
      return;
   }
   using Action = PartRequest::Action;
   auto& request = *context.part_request;
   const auto* part = context.user_parts->find(request.part_id);
   const auto ids = scenecommands::topLevelSelection(context.document);
   const auto* selected = ids.empty() ? nullptr : context.document.scene().find(ids.front());
   if (!request.opened)
   {
      request.opened = true;
      _problem.clear();
      _name = (part != nullptr) ? part->card.name : (selected != nullptr) ? context.user_parts->freeName(selected->name) : std::string();
      ImGui::OpenPopup(popup);
   }
   ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
   if (!ImGui::BeginPopupModal(popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
   {
      context.part_request.reset();
      return;
   }
   const float width = theme::px(dialog_width);
   ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
   bool confirmed = false;
   std::string problem;
   const std::string old_name = (part != nullptr) ? part->card.name : std::string();
   if ((request.action == Action::Save) || (request.action == Action::Rename))
   {
      ImGui::TextUnformatted((request.action == Action::Save) ? "Save the selection as a part of your own:" : "New name:");
      if (ImGui::IsWindowAppearing())
      {
         ImGui::SetKeyboardFocusHere();
      }
      ImGui::SetNextItemWidth(width);
      confirmed = ImGui::InputText("##name", &_name, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
      problem = context.user_parts->nameProblem(_name, request.part_id);
      ImGui::TextDisabled(
         "%s",
         !problem.empty()                   ? problem.c_str()
         : (request.action == Action::Save) ? "You find it in the Parts panel under My Parts, for every scene."
                                            : "Scenes that use it keep the old name."
      );
   }
   else if (request.action == Action::Replace)
   {
      const std::string with = (ids.size() == 1) ? selected->name : (std::to_string(ids.size()) + " selected objects");
      ImGui::TextWrapped("Replace %s with %s?", old_name.c_str(), with.c_str());
      ImGui::TextDisabled("Scenes that use it keep what they have. The part as it is now is lost.");
   }
   else
   {
      ImGui::TextWrapped("Delete %s from My Parts?", old_name.c_str());
      ImGui::TextDisabled("Scenes that use it keep their copy. This cannot be undone.");
   }
   if (!_problem.empty())
   {
      ImGui::TextColored(theme::colors().danger, "%s", _problem.c_str());
   }
   ImGui::PopTextWrapPos();
   ImGui::Spacing();
   ImGui::BeginDisabled(!problem.empty());
   confirmed = ImGui::Button(actionName(request.action)) || confirmed;
   ImGui::EndDisabled();
   ImGui::SameLine();
   bool close = ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape);
   if (confirmed && problem.empty() && !close)
   {
      _problem = run(context, request);
      close = _problem.empty();
   }
   if (close)
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
   if (close)
   {
      context.part_request.reset();
   }
}
