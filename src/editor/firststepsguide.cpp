#include "editor/firststepsguide.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <array>
#include <string>
#include <utility>
#include <vector>

#include "core/firststeps.h"
#include "editor/guidemarks.h"
#include "editor/theme.h"

namespace
{
constexpr float card_width = 420.0f;
constexpr float above_status_bar = 48.0f;

struct Task
{
   const char* title;
   const char* text;
   const char* panel;  //!< brought to the front when the task begins; nullptr for none
   std::vector<std::string> marks;
};

const Task& taskFor(firststeps::Step step)
{
   static const std::array<Task, firststeps::steps.size()> tasks{{
      {"Add a box", "Click Box in the Create panel.", panel_names::create, {"section:Shapes", "shape:box"}},
      {"Make it longer",
       "With the box selected, drag left or right on Length in the Properties panel, or Ctrl+click it and type 40.",
       panel_names::modify,
       {"values"}},
      {"Cut a hole",
       "Click Subtract, so new shapes are cut away. Then click Cylinder: it goes right through the selected box.",
       panel_names::create,
       {"section:Shapes", "mode:Subtract", "shape:cylinder"}},
      {"Move the hole",
       "The cylinder is selected. Drag its red arrow in the view. The hole follows, because nothing is ever final here.",
       nullptr,
       {}},
      {"Pick a material", "Click the box in the view to select it, then click a material.", panel_names::materials, {"panel:materials"}},
      {"Add a light",
       "Open Lights in the Create panel and click Omni, or Sky for daylight.",
       panel_names::create,
       {"section:Lights", "light:Omni"}},
      {"Take it with you",
       "Open Export in the toolbar and pick one, such as STL for 3D printing. You can close its window without saving.",
       nullptr,
       {"toolbar:Export"}},
   }};
   return tasks[static_cast<std::size_t>(step)];
}
}  // namespace

void FirstStepsGuide::start(EditorContext& context)
{
   _active = true;
   enter(context, 0);
}

void FirstStepsGuide::exportOpened()
{
   _exported = true;
}

void FirstStepsGuide::enter(EditorContext& context, std::size_t step)
{
   _step = step;
   _entered = true;
   _exported = false;
   _before = context.document.scene();
   guidemarks::want((step < firststeps::steps.size()) ? taskFor(firststeps::steps[step]).marks : std::vector<std::string>());
}

void FirstStepsGuide::stop()
{
   _active = false;
   _before = Scene();
   guidemarks::want({});
}

const char* FirstStepsGuide::draw(EditorContext& context)
{
   if (!_active)
   {
      return nullptr;
   }
   const std::size_t count = firststeps::steps.size();
   // waits for the end of a drag, so a value or an arrow can be moved as far as wanted
   const bool idle = !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive() && !context.tool_busy;
   if ((_step < count) && idle)
   {
      const auto step = firststeps::steps[_step];
      if (_exported || firststeps::isDone(step, _before, context.document.scene(), context.library))
      {
         enter(context, _step + 1);
      }
   }

   const ImGuiViewport* main = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(
      {main->GetCenter().x, main->WorkPos.y + main->WorkSize.y - theme::px(above_status_bar)}, ImGuiCond_Appearing, {0.5f, 1.0f}
   );
   ImGui::SetNextWindowSize({theme::px(card_width), 0.0f});
   ImGui::PushStyleColor(ImGuiCol_Border, theme::colors().warning);
   bool open = true;
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                  ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings;
   if (ImGui::Begin(ICON_FA_GRADUATION_CAP "  First steps", &open, flags))
   {
      if (_step < count)
      {
         const Task& task = taskFor(firststeps::steps[_step]);
         ImGui::TextDisabled("Step %d of %d", static_cast<int>(_step) + 1, static_cast<int>(count));
         ImGui::PushFont(theme::titleFont());
         ImGui::TextUnformatted(task.title);
         ImGui::PopFont();
         ImGui::TextWrapped("%s", task.text);
         ImGui::Spacing();
         if (ImGui::Button("Skip this step"))
         {
            enter(context, _step + 1);
         }
         ImGui::SameLine();
         open = !ImGui::Button("End") && open;
      }
      else
      {
         ImGui::PushFont(theme::titleFont());
         ImGui::TextUnformatted("That is all you need to begin");
         ImGui::PopFont();
         ImGui::TextWrapped(
            "Add in the Create panel, pick in the Scene list, change in the Properties panel. For everything else, press Ctrl+F "
            "and type what you want to do."
         );
         ImGui::Spacing();
         open = !ImGui::Button("Done") && open;
      }
   }
   ImGui::End();
   ImGui::PopStyleColor();
   if (!open)
   {
      stop();
      return nullptr;
   }
   const bool entered = std::exchange(_entered, false);
   return (entered && (_step < count)) ? taskFor(firststeps::steps[_step]).panel : nullptr;
}
