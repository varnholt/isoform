#include "editor/librarypanel.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cmath>

#include "editor/createpanel.h"
#include "editor/editoricons.h"
#include "editor/modelingtools.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr const char* favourites_list = "Favourites";
constexpr const char* recent_list = "Recent";
constexpr float hover_outline_alpha = 0.6f;
constexpr float size_slider_width = 72.0f;
constexpr int pictures_per_frame = 8;  // read from disk; drawing one takes several frames

std::string tooltipFor(const partsearch::Match& match)
{
   std::string text = match.part->name + "\n" + match.part->category + ": ";
   for (std::size_t i = 0; i < match.part->tags.size(); ++i)
   {
      text += (i > 0 ? ", " : "") + match.part->tags[i];
   }
   if (match.part->kind == NodeKind::Pattern)
   {
      return text +
             "\n\nClick: put it on the selected object as relief; without one it comes on a new sample"
             "\nDrag onto an object: put it there\nChange its size and depth in the Properties panel";
   }
   text += match.part->cutter ? "\n\nCuts the selected object and what is above it in the Scene list"
                                "\nClick: cut at the focus point (view centre)\nDrag onto an object: cut there"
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

std::vector<partsearch::Match> LibraryPanel::shownParts(const EditorContext& context) const
{
   const bool favourites = _group == favourites_list;
   const bool recent = _group == recent_list;
   auto found = partsearch::find(context.library, _search, (favourites || recent) ? std::string() : _group);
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

void LibraryPanel::preparePictures(EditorContext& context, const std::vector<partsearch::Match>& shown)
{
   if (!_initialized)
   {
      _initialized = true;
      std::string error;
      if (!_preview.initialize(PartPreview::userFolder(), error))
      {
         context.log.add(LogWindow::Level::Error, "Part pictures: " + error);
      }
   }
   if (_library_revision != context.library.revision())
   {
      // read again from disk, except for the parts that changed
      _library_revision = context.library.revision();
      _preview.clear();
      _failed.clear();
   }
   int read = 0;
   for (const auto& match : shown)
   {
      const auto& part = *match.part;
      if ((_preview.texture(part.id) != 0) || _failed.contains(part.id))
      {
         continue;
      }
      const int drawn = _preview.drawnCount();
      const auto texture = _preview.poll(context.library, part);
      if (texture == 0u)
      {
         _failed.insert(part.id);
         context.log.add(LogWindow::Level::Error, "Part picture: " + part.name + " did not render");
      }
      if (!texture || (_preview.drawnCount() != drawn) || (++read == pictures_per_frame))
      {
         return;
      }
   }
}

void LibraryPanel::drawTile(EditorContext& context, const partsearch::Match& match, float width)
{
   const auto& part = *match.part;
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
      context.create_values = match.preset;
      if (part.kind == NodeKind::Pattern)
      {
         modelingtools::applyPattern(context, part, context.document.primary(), context.focus_point());
      }
      else
      {
         modelingtools::createObject(context, part, mode, context.focus_point());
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

   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float rounding = theme::px(widgets::tile_rounding);
   draw->AddRectFilled(min, max, theme::color(hovered ? theme::colors().field_hovered : theme::colors().raised_background), rounding);
   if (const auto texture = _preview.texture(part.id); texture != 0)
   {
      draw->AddImageRounded(static_cast<ImTextureID>(texture), min, {max.x, min.y + width}, {0, 1}, {1, 0}, IM_COL32_WHITE, rounding);
   }
   else
   {
      const ImVec2 icon = ImGui::CalcTextSize(ICON_FA_GEARS);
      draw->AddText(
         {min.x + (width - icon.x) * 0.5f, min.y + (width - icon.y) * 0.5f}, theme::color(theme::colors().text_dim), ICON_FA_GEARS
      );
   }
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
   ImGui::PushStyleColor(ImGuiCol_Text, is_favourite ? theme::colors().warning : theme::colors().text_dim);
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
   if (!ImGui::Begin(panel_names::library))
   {
      ImGui::End();
      return;
   }
   const float slider = theme::px(size_slider_width);
   ImGui::SetNextItemWidth(-(slider + ImGui::GetStyle().ItemSpacing.x));
   ImGui::InputTextWithHint("##search", ICON_FA_MAGNIFYING_GLASS "  Search: screw, allen, m6 ...", &_search);
   ImGui::SameLine();
   ImGui::SetNextItemWidth(slider);
   float& picture_size = context.settings.part_picture_size;
   ImGui::SliderFloat("##size", &picture_size, smallest_part_picture, largest_part_picture, ICON_FA_IMAGE, ImGuiSliderFlags_NoInput);
   widgets::tooltip("Size of the pictures\nCtrl+mouse wheel over the parts does the same");
   drawGroups(partsearch::groups(context.library));
   ImGui::Spacing();
   // the parts scroll by themselves, so the search field stays in reach
   // with Ctrl the wheel changes the picture size instead
   ImGui::BeginChild(
      "##parts", {0, 0}, ImGuiChildFlags_None, ImGui::GetIO().KeyCtrl ? ImGuiWindowFlags_NoScrollWithMouse : ImGuiWindowFlags_None
   );
   if (ImGui::GetIO().KeyCtrl && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
   {
      picture_size = std::clamp(picture_size * std::pow(1.15f, ImGui::GetIO().MouseWheel), smallest_part_picture, largest_part_picture);
   }

   const auto shown = shownParts(context);
   preparePictures(context, shown);
   if (shown.empty())
   {
      const char* message = !_search.empty()            ? "No part fits. Try fewer words or another group."
                            : _group == favourites_list ? "No favourites yet. Click the star on a part to keep it here."
                                                        : "Parts you use show up here.";
      ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().text_dim);
      ImGui::TextWrapped("%s", message);
      ImGui::PopStyleColor();
   }
   const float spacing = ImGui::GetStyle().ItemSpacing.x;
   const float available = ImGui::GetContentRegionAvail().x;
   // The pictures fill the row, so the slider changes how many stand side by side.
   const int columns = std::max(1, static_cast<int>((available + spacing) / (theme::px(picture_size) + spacing)));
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
