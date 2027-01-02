#include "editor/librarypanel.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/linepart.h"
#include "editor/createpanel.h"
#include "editor/editoricons.h"
#include "editor/partpictures.h"
#include "editor/partplacing.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr const char* favourites_list = "Favourites";
constexpr const char* recent_list = "Recent";
constexpr float picture_share = 0.84f;
constexpr float hover_outline_alpha = 0.6f;

std::string tooltipFor(const partsearch::Match& match)
{
   if (userparts::isPartId(match.part->id))
   {
      return match.part->name +
             "\nOne of your own parts\n\nClick: create a copy at the focus point (view centre)\nDrag into the viewport: drop it there"
             "\nRight-click: rename, replace or delete it";
   }
   std::string text = match.part->name + "\n" + match.part->category + ": ";
   for (std::size_t i = 0; i < match.part->tags.size(); ++i)
   {
      text += (i > 0 ? ", " : "") + match.part->tags[i];
   }
   if (match.part->kind == NodeKind::Pattern)
   {
      return text +
             "\n\nClick: choose between the selected object and a new sample; with nothing selected a sample is added"
             "\nDrag onto an object: put it there\nChange its size and depth in the Properties panel";
   }
   if (linepart::isLine(*match.part))
   {
      return text +
             "\n\nClick, then draw it in the view: press where it starts and drag to where it ends"
             "\nDrag into the viewport: drop one of the usual length there"
             "\nChange its size in the Properties panel";
   }
   text += match.part->cutter ? "\n\nCuts an object and what is above it in the Scene list"
                                "\nClick: choose between the selected object and a new plate; with nothing selected a plate is added"
                                "\nDrag onto an object: cut there"
                              : "\n\nClick: create it at the focus point (view centre)\nDrag into the viewport: drop it there";
   text += "\nChange its size and length in the Properties panel";
   return text;
}
}  // namespace

void LibraryPanel::drawGroups(const std::vector<std::string>& groups)
{
   std::vector<std::string> names{""};
   names.insert(names.end(), groups.begin(), groups.end());
   names.emplace_back(favourites_list);
   names.emplace_back(recent_list);
   for (std::size_t i = 0; i < names.size(); ++i)
   {
      const char* label = names[i].empty() ? "All" : names[i].c_str();
      if (i > 0)
      {
         widgets::sameLineIfFits(widgets::buttonWidth(label), ImGui::GetStyle().ItemInnerSpacing.x);
      }
      const bool active = _group == names[i];
      ImGui::PushStyleColor(ImGuiCol_Button, active ? theme::colors().accent : theme::colors().field_background);
      ImGui::PushStyleColor(ImGuiCol_Text, active ? theme::colors().text : theme::colors().text_dim);
      if (ImGui::Button(label))
      {
         _group = names[i];
      }
      ImGui::PopStyleColor(2);
   }
}

void LibraryPanel::ownPartMenu(EditorContext& context, const std::string& id)
{
   if (!ImGui::BeginPopupContextItem("##own_part"))
   {
      return;
   }
   using Action = PartRequest::Action;
   if (ImGui::MenuItem(ICON_FA_PEN "  Rename..."))
   {
      context.part_request = PartRequest{.action = Action::Rename, .part_id = id};
   }
   if (ImGui::MenuItem(ICON_FA_ROTATE "  Replace with the selection...", nullptr, false, !context.document.selection().empty()))
   {
      context.part_request = PartRequest{.action = Action::Replace, .part_id = id};
   }
   if (ImGui::MenuItem(ICON_FA_TRASH_CAN "  Delete..."))
   {
      context.part_request = PartRequest{.action = Action::Delete, .part_id = id};
   }
   ImGui::EndPopup();
}

std::vector<partsearch::Match> LibraryPanel::shownParts(const EditorContext& context) const
{
   const bool favourites = _group == favourites_list;
   const bool recent = _group == recent_list;
   auto found = partsearch::find(
      context.library,
      _search,
      (favourites || recent) ? std::string() : _group,
      (context.user_parts != nullptr) ? context.user_parts->cards() : std::vector<const NodeType*>()
   );
   if (favourites || recent)
   {
      const auto& kept = favourites ? context.settings.favourite_parts : context.settings.recent_parts;
      std::erase_if(found, [&](const partsearch::Match& match) { return std::ranges::find(kept, match.part->id) == kept.end(); });
      std::ranges::stable_sort(
         found, {}, [&](const partsearch::Match& match) { return std::ranges::find(kept, match.part->id) - kept.begin(); }
      );
   }
   return found;
}

void LibraryPanel::drawTile(EditorContext& context, const partsearch::Match& match, float width)
{
   const auto& part = *match.part;
   const auto* own = (context.user_parts != nullptr) ? context.user_parts->find(part.id) : nullptr;
   const auto mode = part.cutter ? BooleanMode::Subtract : BooleanMode::Union;
   auto& settings = context.settings;
   const ImVec2 min = ImGui::GetCursorScreenPos();
   const float gap = ImGui::GetStyle().ItemInnerSpacing.y;
   const float line = ImGui::GetTextLineHeight();
   const ImVec2 size{width, width + 2.0f * (line + gap)};
   const ImVec2 max{min.x + size.x, min.y + size.y};
   ImGui::PushID(part.id.c_str());
   ImGui::SetNextItemAllowOverlap();
   const bool clicked = ImGui::InvisibleButton("##part", size);
   const bool hovered = ImGui::IsItemHovered();
   const auto remember = [&]
   {
      std::erase(settings.recent_parts, part.id);
      settings.recent_parts.insert(settings.recent_parts.begin(), part.id);
      settings.recent_parts.resize(std::min(settings.recent_parts.size(), max_recent_parts));
   };
   if (clicked)
   {
      if (own != nullptr)
      {
         partplacing::placeOwn(context, *own, context.focus_point());
      }
      else
      {
         partplacing::click(context, part, match.preset);
      }
      remember();
   }
   if (ImGui::BeginDragDropSource())
   {
      ImGui::SetDragDropPayload(create_payload, part.id.c_str(), part.id.size() + 1);
      context.create_mode = mode;
      context.create_values = match.preset;
      ImGui::TextUnformatted(part.name.c_str());
      ImGui::EndDragDropSource();
   }
   widgets::tooltip(tooltipFor(match).c_str());
   if (own != nullptr)
   {
      ownPartMenu(context, part.id);
   }

   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float rounding = theme::px(widgets::tile_rounding);
   draw->AddRectFilled(min, max, theme::color(hovered ? theme::colors().field_hovered : theme::colors().raised_background), rounding);
   const float side = picture_share * width;
   const float inset = 0.5f * (width - side);
   context.pictures->draw(draw, part.id, {min.x + inset, min.y + inset}, side);
   if (hovered)
   {
      draw->AddRect(min, max, theme::color(theme::colors().accent, hover_outline_alpha), rounding);
   }
   // the name on up to two lines
   draw->PushClipRect(min, max, true);
   draw->AddText(
      ImGui::GetFont(),
      ImGui::GetFontSize(),
      {min.x + gap, min.y + width},
      theme::color(theme::colors().text),
      part.name.c_str(),
      nullptr,
      width - 2.0f * gap
   );
   draw->PopClipRect();

   const auto favourite = std::ranges::find(settings.favourite_parts, part.id);
   const bool is_favourite = favourite != settings.favourite_parts.end();
   ImGui::SetCursorScreenPos({max.x - ImGui::GetFrameHeight(), min.y});
   ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
   ImGui::PushStyleColor(ImGuiCol_Text, is_favourite ? theme::colors().warning : theme::offIcon(theme::colors().text_dim));
   if (ImGui::Button(ICON_FA_STAR, {ImGui::GetFrameHeight(), ImGui::GetFrameHeight()}))
   {
      if (is_favourite)
      {
         settings.favourite_parts.erase(favourite);
      }
      else
      {
         settings.favourite_parts.push_back(part.id);
      }
   }
   ImGui::PopStyleColor(2);
   widgets::tooltip(is_favourite ? "Remove from Favourites" : "Add to Favourites");
   ImGui::SetCursorScreenPos(min);
   ImGui::Dummy(size);
   ImGui::PopID();
}

void LibraryPanel::draw(EditorContext& context)
{
   if (std::exchange(context.show_own_parts, false))
   {
      _group = UserParts::group;
      _search.clear();
      ImGui::SetNextWindowFocus();
   }
   if (!ImGui::Begin(panel_names::library))
   {
      ImGui::End();
      return;
   }
   const float slider = widgets::tileSizeSliderWidth();
   ImGui::SetNextItemWidth(-(slider + ImGui::GetStyle().ItemSpacing.x));
   ImGui::InputTextWithHint("##search", ICON_FA_MAGNIFYING_GLASS "  Search: screw, allen, m6 ...", &_search);
   ImGui::SameLine();
   float& picture_size = context.settings.part_picture_size;
   widgets::tileSizeSlider(picture_size, smallest_part_picture, largest_part_picture);
   auto groups = partsearch::groups(context.library);
   if (context.user_parts != nullptr)
   {
      groups.emplace_back(UserParts::group);
   }
   drawGroups(groups);
   ImGui::Spacing();
   // the parts scroll by themselves, so the search field stays in reach
   // with Ctrl the wheel changes the picture size instead
   ImGui::BeginChild("##parts", {0, 0}, ImGuiChildFlags_None, widgets::tileWindowFlags());
   widgets::tileSizeWheel(picture_size, smallest_part_picture, largest_part_picture);

   const auto shown = shownParts(context);
   std::vector<const NodeType*> parts;
   for (const auto& match : shown)
   {
      parts.push_back(match.part);
   }
   context.pictures->prepare(context.library, context.log, parts, context.user_parts);
   if (shown.empty())
   {
      const char* message = !_search.empty() ? "No part fits. Try fewer words or another group."
                            : _group == UserParts::group
                               ? "No parts of your own yet. Right-click an object or group in the scene and choose Save as part."
                            : _group == favourites_list ? "No favourites yet. Click the star on a part to keep it here."
                                                        : "Parts you use show up here.";
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().text_dim);
      ImGui::TextWrapped("%s", message);
      ImGui::PopStyleColor();
   }
   const float spacing = ImGui::GetStyle().ItemSpacing.x;
   const float available = ImGui::GetContentRegionAvail().x;
   // The pictures fill the row, so the slider changes how many stand side by side.
   const int columns = widgets::tileColumns(available, picture_size);
   const float width = (available - spacing * static_cast<float>(columns - 1)) / static_cast<float>(columns);
   for (std::size_t i = 0; i < shown.size(); ++i)
   {
      if ((i % static_cast<std::size_t>(columns)) != 0)
      {
         ImGui::SameLine();
      }
      drawTile(context, shown[i], width);
   }
   ImGui::EndChild();
   ImGui::End();
}
