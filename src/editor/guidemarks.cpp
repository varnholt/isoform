#include "editor/guidemarks.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <utility>

#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float gap = 3.0f;
constexpr float thickness = 3.0f;

std::vector<std::string>& wanted()
{
   static std::vector<std::string> names;
   return names;
}

/// \brief the wanted names not scrolled to yet.
std::vector<std::string>& unrevealed()
{
   static std::vector<std::string> names;
   return names;
}

void outline(const ImVec2& min, const ImVec2& max)
{
   const float space = theme::px(gap);
   ImGui::GetWindowDrawList()->AddRect(
      {min.x - space, min.y - space},
      {max.x + space, max.y + space},
      theme::color(theme::colors().warning),
      theme::px(widgets::tile_rounding),
      0,
      theme::px(thickness)
   );
}
}  // namespace

void guidemarks::want(std::vector<std::string> names)
{
   unrevealed() = names;
   wanted() = std::move(names);
}

void guidemarks::item(std::string_view name)
{
   area(name, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

void guidemarks::reveal(std::string_view name)
{
   if (std::erase(unrevealed(), name) > 0)
   {
      const ImRect rect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
      ImGui::ScrollToRect(ImGui::GetCurrentWindow(), rect, ImGuiScrollFlags_KeepVisibleEdgeY);
   }
}

void guidemarks::area(std::string_view name, const ImVec2& min, const ImVec2& max)
{
   if (std::ranges::find(wanted(), name) != wanted().end())
   {
      outline(min, max);
   }
}

void guidemarks::window(std::string_view name)
{
   if (std::ranges::find(wanted(), name) != wanted().end())
   {
      const ImVec2 min = ImGui::GetWindowPos();
      const ImVec2 size = ImGui::GetWindowSize();
      const float inside = theme::px(gap + thickness);
      ImGui::PushClipRect(min, {min.x + size.x, min.y + size.y}, false);
      outline({min.x + inside, min.y + inside}, {min.x + size.x - inside, min.y + size.y - inside});
      ImGui::PopClipRect();
   }
}
