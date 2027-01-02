#include "editor/valuecard.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <glm/common.hpp>
#include <optional>
#include <string>

#include "core/mainvalues.h"
#include "editor/linetool.h"
#include "editor/theme.h"
#include "editor/viewportoverlay.h"
#include "editor/widgets.h"

namespace
{
constexpr float card_width = 270.0f;  // unscaled pixels
constexpr float object_gap = 28.0f;   // leaves the object's outline and the gizmo's ends free
constexpr float view_margin = 12.0f;
constexpr double longest_wait = 1.5;  // seconds to wait for the object's size before it is placed without

struct ScreenBox
{
   glm::vec2 min{FLT_MAX};
   glm::vec2 max{-FLT_MAX};
};

/// \brief the part of the view an object covers; nothing when it is behind the eye or not measured.
std::optional<ScreenBox>
screenBox(const EditorContext& context, int id, const glm::mat4& view_projection, const glm::vec2& origin, const glm::vec2& size)
{
   const auto box = (context.scene_bounds != nullptr) ? context.scene_bounds->boundsOf(id) : std::nullopt;
   if (!box)
   {
      return std::nullopt;
   }
   ScreenBox covered;
   for (int corner = 0; corner < 8; ++corner)
   {
      const glm::bvec3 upper{(corner & 1) != 0, (corner & 2) != 0, (corner & 4) != 0};
      const auto at = viewportoverlay::worldToScreen(view_projection, origin, size, glm::mix(box->min, box->max, upper));
      if (!at)
      {
         return std::nullopt;
      }
      covered.min = glm::min(covered.min, *at);
      covered.max = glm::max(covered.max, *at);
   }
   covered.min = glm::clamp(covered.min, origin, origin + size);
   covered.max = glm::clamp(covered.max, origin, origin + size);
   return covered;
}

/// \brief where the card goes: right of the object, else left, below or above it, wherever it fits; else the lower left corner.
glm::vec2 placeBeside(const ScreenBox& object, const glm::vec2& card, const glm::vec2& origin, const glm::vec2& size)
{
   const float gap = theme::px(object_gap);
   const glm::vec2 low = origin + theme::px(view_margin);
   const glm::vec2 high = glm::max(low, origin + size - theme::px(view_margin) - card);
   const glm::vec2 centred = glm::clamp(0.5f * (object.min + object.max - card), low, high);
   if (const float right = object.max.x + gap; right <= high.x)
   {
      return {right, centred.y};
   }
   if (const float left = object.min.x - gap - card.x; left >= low.x)
   {
      return {left, centred.y};
   }
   if (const float below = object.max.y + gap; below <= high.y)
   {
      return {centred.x, below};
   }
   if (const float above = object.min.y - gap - card.y; above >= low.y)
   {
      return {centred.x, above};
   }
   return {low.x, high.y};
}

bool drawValues(const EditorContext& context, const MainValues& values)
{
   bool changed = false;
   ImGui::PushID(values.type->id.c_str());
   for (const int index : values.parameters)
   {
      const ParameterSpec& spec = values.type->parameters[static_cast<std::size_t>(index)];
      changed = ((spec.type == ParameterType::Text)
                    ? widgets::textParameter(spec, values.node->text)
                    : widgets::parameter(spec, values.node->values[static_cast<std::size_t>(index)], context.settings.display_unit)) ||
                changed;
   }
   ImGui::PopID();
   return changed;
}

/// \brief leads to the Properties panel, which has the values the card leaves out.
void drawMoreButton(EditorContext& context, int left_out, PropertiesPage page)
{
   const std::string label = std::to_string(left_out) + " more in Properties";
   if (ImGui::Button(label.c_str(), {-FLT_MIN, 0.0f}))
   {
      context.settings.right_collapsed = false;
      context.properties_page = page;
      context.value_card.reset();
   }
}
}  // namespace

void valuecard::openForSelection(EditorContext& context)
{
   SceneObject* object = context.document.scene().find(context.document.primary());
   context.value_card.reset();
   if (context.active_tool == linetool::tool_id)
   {
      context.active_tool.clear();  // something else was added instead of drawing the rope; the card needs the view
   }
   if ((object != nullptr) && !mainValues(*object, context.library).empty())
   {
      context.value_card = ValueCard{.object_id = object->id, .opened_at = ImGui::GetTime()};
   }
}

void valuecard::draw(EditorContext& context, const glm::mat4& view_projection, const glm::vec2& origin, const glm::vec2& size)
{
   if (!context.value_card)
   {
      return;
   }
   SceneObject* object = context.document.scene().find(context.value_card->object_id);
   if ((object == nullptr) || (context.document.primary() != object->id) || !context.active_tool.empty())
   {
      context.value_card.reset();
      return;
   }
   const auto values = mainValues(*object, context.library);
   if (values.empty())
   {
      context.value_card.reset();
      return;
   }
   ValueCard& card = *context.value_card;
   const auto covered = screenBox(context, object->id, view_projection, origin, size);
   if (!covered && !card.placed && (ImGui::GetTime() - card.opened_at < longest_wait))
   {
      return;
   }
   // It follows its object until the mouse is on it: a card that moved with every step of a value would leave the arrows
   // being clicked. Moving the camera brings it back beside the object.
   const bool camera_moved = card.view_projection != view_projection;
   if (!card.moved_by_hand && !card.hovered && (covered || !card.placed) && (!card.used || camera_moved || !card.placed))
   {
      const ScreenBox middle{origin + 0.5f * size, origin + 0.5f * size};
      card.position = glm::round(placeBeside(covered.value_or(middle), card.size, origin, size));
      card.used = card.used && !camera_moved;
      card.placed = covered.has_value();
      ImGui::SetNextWindowPos({card.position.x, card.position.y});
   }
   card.view_projection = view_projection;

   ImGui::SetNextWindowSize({theme::px(card_width), 0.0f});
   const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize |
                                  ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings;
   const std::string& title = values.front().type->name;
   bool open = true;
   bool changed = false;
   if (ImGui::Begin((title + "###value_card").c_str(), &open, flags))
   {
      int left_out = 0;
      for (const MainValues& group : values)
      {
         changed = drawValues(context, group) || changed;
         left_out += group.left_out;
      }
      if (left_out > 0)
      {
         const bool pattern = values.front().node != &object->shape;
         drawMoreButton(context, left_out, pattern ? PropertiesPage::Modifiers : PropertiesPage::Shape);
      }
   }
   if (context.value_card)
   {
      const ImVec2 at = ImGui::GetWindowPos();
      const bool shown_where_placed = !ImGui::IsWindowAppearing();
      card.size = {ImGui::GetWindowSize().x, ImGui::GetWindowSize().y};
      card.hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
      card.used = card.used || card.hovered || changed;
      card.moved_by_hand =
         card.moved_by_hand || (shown_where_placed && card.hovered && ((at.x != card.position.x) || (at.y != card.position.y)));
   }
   if (!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
   {
      // a click into the maximized view would cover it
      ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
   }
   ImGui::End();
   if (changed)
   {
      context.document.touch();
   }
   if (!open)
   {
      context.value_card.reset();
   }
}
