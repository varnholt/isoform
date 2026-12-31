#include "editor/howtoguide.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <string>
#include <utility>

#include "editor/guidemarks.h"
#include "editor/theme.h"

namespace
{
constexpr float card_width = 420.0f;
constexpr float card_margin = 20.0f;
constexpr float below_tabs = 48.0f;

/// \brief puts the next window into the middle part of the editor, where the viewport and the Creator are.
void placeCard(howto::Step::CardPlace place)
{
   const ImGuiWindow* viewport = ImGui::FindWindowByName(panel_names::viewport);
   const ImGuiViewport* main = ImGui::GetMainViewport();
   const ImVec2 pos = (viewport != nullptr) ? viewport->Pos : main->WorkPos;
   const ImVec2 size = (viewport != nullptr) ? viewport->Size : main->WorkSize;
   if (place == howto::Step::CardPlace::TopRight)
   {
      ImGui::SetNextWindowPos({pos.x + size.x - theme::px(card_margin), pos.y + theme::px(below_tabs)}, ImGuiCond_Always, {1.0f, 0.0f});
      return;
   }
   ImGui::SetNextWindowPos({pos.x + 0.5f * size.x, pos.y + size.y - theme::px(card_margin)}, ImGuiCond_Always, {0.5f, 1.0f});
}
}  // namespace

void HowToGuide::start(const EditorContext& context, const OrbitCamera& camera, const howto::Task& task)
{
   _task = &task;
   _task_start = howto::startOf(context, camera);
   _mode_before = context.create_mode;
   _steps.clear();
   for (const howto::Step& step : task.steps)
   {
      if (!step.needless || !step.needless(context))
      {
         _steps.push_back(&step);
      }
   }
   enter(context, camera, 0);
}

void HowToGuide::exportOpened()
{
   _export_opened = true;
}

void HowToGuide::enter(const EditorContext& context, const OrbitCamera& camera, std::size_t step)
{
   if (step >= _steps.size())
   {
      stop();
      return;
   }
   _place_card = (step == 0) || (_steps[step]->card_place != _steps[_step]->card_place);
   _step = step;
   _entered = true;
   _export_opened = false;
   _step_start = howto::startOf(context, camera);
   guidemarks::want(_steps[step]->marks);
}

void HowToGuide::stop()
{
   _task = nullptr;
   _task_start = {};
   _step_start = {};
   guidemarks::want({});
}

bool HowToGuide::isStepDone(const EditorContext& context, const OrbitCamera& camera) const
{
   const howto::Step& step = *_steps[_step];
   return step.done(step.since_task_began ? _task_start : _step_start, {context, camera, _export_opened});
}

std::vector<const char*> HowToGuide::draw(EditorContext& context, const OrbitCamera& camera)
{
   if (_task == nullptr)
   {
      return {};
   }
   const howto::Step& step = *_steps[_step];
   const bool done = isStepDone(context, camera);
   // waits for the end of a drag, so a value or an arrow can be moved as far as wanted
   const bool idle = !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive() && !context.tool_busy;
   bool go_on = done && idle && (step.leaves == howto::Step::Leaves::WhenDone);

   if (std::exchange(_place_card, false))
   {
      placeCard(step.card_place);
   }
   ImGui::SetNextWindowSize({theme::px(card_width), 0.0f});
   ImGui::PushStyleColor(ImGuiCol_Border, theme::colors().warning);
   bool open = true;
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                  ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings;
   if (ImGui::Begin((_task->icon + "  " + _task->name + "###howto").c_str(), &open, flags))
   {
      const bool last = (_step + 1 == _steps.size());
      ImGui::TextDisabled("Step %d of %d", static_cast<int>(_step) + 1, static_cast<int>(_steps.size()));
      ImGui::PushFont(theme::titleFont());
      ImGui::TextUnformatted(step.title.c_str());
      ImGui::PopFont();
      ImGui::TextWrapped("%s", step.text.c_str());
      ImGui::Spacing();
      ImGui::PushStyleColor(ImGuiCol_Button, done ? theme::colors().accent : theme::colors().field_background);
      go_on = ImGui::Button(!done ? "Skip this step" : (last ? "Done" : "Next")) || go_on;
      ImGui::PopStyleColor();
      ImGui::SameLine();
      if (ImGui::Button("Something else..."))
      {
         context.commands.post(Command::ShowHowTo);
         open = false;
      }
   }
   ImGui::End();
   ImGui::PopStyleColor();
   if (go_on)
   {
      enter(context, camera, _step + 1);
   }
   if (!open)
   {
      stop();
   }
   if (_task == nullptr)
   {
      context.create_mode = _mode_before;
      return {};
   }
   return std::exchange(_entered, false) ? _steps[_step]->panels : std::vector<const char*>();
}
