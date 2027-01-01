#include "editor/howtopage.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "editor/howto.h"
#include "editor/theme.h"

namespace
{
const char* const title = ICON_FA_SIGNS_POST "  Show me how###howto_page";
constexpr float page_width = 900.0f;
constexpr float tile_height = 76.0f;
constexpr float icon_column = 46.0f;
constexpr float icon_scale = 1.4f;
constexpr float padding = 12.0f;

bool taskTile(const howto::Task& task, float width)
{
   const ImVec2 min = ImGui::GetCursorScreenPos();
   const ImVec2 size{width, theme::px(tile_height)};
   ImGui::PushStyleColor(ImGuiCol_Button, theme::colors().field_background);
   const bool clicked = ImGui::Button(("##" + task.id).c_str(), size);
   ImGui::PopStyleColor();

   ImDrawList* list = ImGui::GetWindowDrawList();
   ImFont* font = ImGui::GetFont();
   const float font_size = ImGui::GetFontSize();
   const float icon_size = icon_scale * font_size;
   const ImVec2 icon = font->CalcTextSizeA(icon_size, FLT_MAX, 0.0f, task.icon.c_str());
   const float column = theme::px(icon_column);
   list->AddText(
      font,
      icon_size,
      {min.x + 0.5f * (column - icon.x), min.y + 0.5f * (size.y - icon.y)},
      theme::color(theme::colors().accent),
      task.icon.c_str()
   );
   const float wrap = size.x - column - theme::px(padding);
   const float name_height = font_size + theme::px(4.0f);
   const float about_height = font->CalcTextSizeA(font_size, FLT_MAX, wrap, task.about.c_str()).y;
   const ImVec2 text{min.x + column, min.y + 0.5f * (size.y - name_height - about_height)};
   list->AddText(theme::boldFont(), font_size, text, theme::color(theme::colors().text), task.name.c_str());
   list->AddText(
      font, font_size, {text.x, text.y + name_height}, theme::color(theme::colors().text_dim), task.about.c_str(), nullptr, wrap
   );
   return clicked;
}

std::vector<std::string> groupNames()
{
   std::vector<std::string> names;
   for (const howto::Task& task : howto::tasks())
   {
      if (std::ranges::find(names, task.group) == names.end())
      {
         names.push_back(task.group);
      }
   }
   return names;
}

const howto::Task* drawGroup(const std::string& group, float width)
{
   const howto::Task* picked = nullptr;
   ImGui::BeginGroup();
   ImGui::AlignTextToFramePadding();  // the same height in every column
   ImGui::PushFont(theme::boldFont());
   ImGui::TextUnformatted(group.c_str());
   ImGui::PopFont();
   for (const howto::Task& task : howto::tasks())
   {
      if ((task.group == group) && taskTile(task, width))
      {
         picked = &task;
      }
   }
   ImGui::EndGroup();
   return picked;
}
}  // namespace

void HowToPage::show()
{
   _open_requested = true;
}

void HowToPage::draw(EditorContext& context)
{
   if (std::exchange(_open_requested, false))
   {
      ImGui::OpenPopup(title);
   }
   const ImGuiViewport* main = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(main->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
   ImGui::SetNextWindowSize({std::min(theme::px(page_width), 0.95f * main->WorkSize.x), 0.0f});
   bool open = true;
   if (!ImGui::BeginPopupModal(title, &open, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings))
   {
      return;
   }
   ImGui::PushFont(theme::titleFont());
   ImGui::TextUnformatted("What do you want to do?");
   ImGui::PopFont();
   ImGui::TextDisabled("Pick a task. The guide points at the buttons while you do it in your own scene.");
   ImGui::Spacing();

   // the last group spans the page: it is for the first visit, the columns above are for every day
   const std::vector<std::string> groups = groupNames();
   const std::size_t columns = groups.size() - 1;
   const howto::Task* picked = nullptr;
   const auto draw_group = [&picked](const std::string& group)
   {
      if (const howto::Task* task = drawGroup(group, ImGui::GetContentRegionAvail().x))
      {
         picked = task;
      }
   };
   ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, {theme::px(0.5f * padding), 0.0f});
   if (ImGui::BeginTable("##groups", static_cast<int>(columns), ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX))
   {
      for (std::size_t i = 0; i < columns; ++i)
      {
         ImGui::TableNextColumn();
         draw_group(groups[i]);
      }
      ImGui::EndTable();
   }
   ImGui::PopStyleVar();
   ImGui::Spacing();
   draw_group(groups.back());
   if (picked != nullptr)
   {
      context.how_to_request = picked->id;
   }
   if ((picked != nullptr) || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
}
