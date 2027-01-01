#include "editor/widgets.h"

#include <IconsFontAwesome6.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include "editor/guidemarks.h"
#include "editor/settings.h"
#include "editor/theme.h"

namespace widgets
{
namespace
{
constexpr float size_slider_width = 72.0f;
constexpr float wheel_size_step = 1.15f;
constexpr float smallest_named_tile = 54.0f;
}  // namespace

int tileColumns(float available, float tile_size)
{
   const float spacing = ImGui::GetStyle().ItemSpacing.x;
   return std::max(1, static_cast<int>((available + spacing) / (theme::px(tile_size) + spacing)));
}

float tileSizeSliderWidth()
{
   return theme::px(size_slider_width);
}

void tileSizeSlider(float& size, float smallest, float largest)
{
   ImGui::SetNextItemWidth(tileSizeSliderWidth());
   ImGui::SliderFloat("##size", &size, smallest, largest, ICON_FA_IMAGE, ImGuiSliderFlags_NoInput);
   tooltip("Size of the pictures\nCtrl+mouse wheel over them does the same");
}

void tileSizeWheel(float& size, float smallest, float largest)
{
   const ImGuiHoveredFlags hovered = ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem;
   if (ImGui::GetIO().KeyCtrl && ImGui::IsWindowHovered(hovered))
   {
      size = std::clamp(size * std::pow(wheel_size_step, ImGui::GetIO().MouseWheel), smallest, largest);
   }
}

ImGuiWindowFlags tileWindowFlags()
{
   return ImGui::GetIO().KeyCtrl ? ImGuiWindowFlags_NoScrollWithMouse : ImGuiWindowFlags_None;
}

void tileSizeRow(float& size)
{
   ImGui::AlignTextToFramePadding();
   ImGui::TextUnformatted("Size");
   ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
   tileSizeSlider(size, smallest_tile, largest_tile);
   tileSizeWheel(size, smallest_tile, largest_tile);
}

bool tileShowsName(float width)
{
   return width >= theme::px(smallest_named_tile);
}

namespace
{
constexpr float label_share = 0.38f;
constexpr float min_label_width = 84.0f;
constexpr float max_label_width = 150.0f;

// Drag speeds per pixel of mouse movement; Shift drags ten times faster, Alt ten times slower (ImGui).
constexpr float length_speed_mm = 0.1f;
constexpr float angle_speed_degrees = 0.5f;
constexpr float scalar_speed = 0.01f;
constexpr float count_speed = 0.05f;

// The step arrows: their width as a share of the field height, the gap to the field, and the arrow size.
constexpr float stepper_width_share = 0.6f;
constexpr float stepper_gap = 1.0f;
constexpr float stepper_arrow_share = 0.32f;
constexpr float fast_step_factor = 10.0f;
constexpr float fine_step_factor = 0.1f;
// Holding an arrow and moving the mouse this many pixels up or down turns the press into a drag (3ds Max spinners).
constexpr float stepper_drag_threshold = 3.0f;

StepSnap step_snap;
int stepper_hovered_frame = -1;

constexpr float badge_size = 16.0f;
constexpr float badge_rounding = 3.0f;
constexpr float badge_stroke = 2.0f;
constexpr float badge_inset = 4.0f;
// The arch of the intersect sign is a little narrower than the plus and minus.
constexpr float arch_width_share = 0.75f;
constexpr float active_mode_alpha = 0.35f;
constexpr float inactive_badge_alpha = 0.6f;

const char* lengthFormat(DisplayUnit unit)
{
   switch (unit)
   {
      case DisplayUnit::Millimetre:
         return "%.2f mm";
      case DisplayUnit::Centimetre:
         return "%.3f cm";
      case DisplayUnit::Metre:
         return "%.4f m";
      case DisplayUnit::Inch:
         return "%.3f in";
   }
   return "%.2f";
}

const char* lengthNumberFormat(DisplayUnit unit)
{
   switch (unit)
   {
      case DisplayUnit::Millimetre:
         return "%.2f";
      case DisplayUnit::Centimetre:
      case DisplayUnit::Inch:
         return "%.3f";
      case DisplayUnit::Metre:
         return "%.4f";
   }
   return "%.2f";
}

float finiteOr(float value, float fallback)
{
   return std::isfinite(value) ? value : fallback;
}

std::string rangeText(const ParameterSpec& spec, DisplayUnit unit)
{
   auto shown = [&](float value)
   {
      if (spec.unit == ParameterUnit::Length)
      {
         return formatLength(value, unit);
      }
      char text[32];
      std::snprintf(text, sizeof(text), (spec.unit == ParameterUnit::Angle) ? "%g\xc2\xb0" : "%g", value);
      return std::string(text);
   };
   const bool has_min = std::isfinite(spec.min_value);
   const bool has_max = std::isfinite(spec.max_value);
   if (has_min && has_max)
   {
      return "Range: " + shown(spec.min_value) + " to " + shown(spec.max_value);
   }
   if (has_min)
   {
      return "At least " + shown(spec.min_value);
   }
   if (has_max)
   {
      return "At most " + shown(spec.max_value);
   }
   return "No limits";
}

/// returns the spec's format, or its narrow format where the value would not fit into the field.
const char* fittingFormat(const NumberSpec& spec, float value, float field_width)
{
   if ((spec.zero_name != nullptr) && (value == 0.0f))
   {
      return spec.zero_name;
   }
   if (spec.narrow_format == nullptr)
   {
      return spec.format;
   }
   char text[64];
   std::snprintf(text, sizeof(text), spec.format, value);
   const float needed = ImGui::CalcTextSize(text).x + 2.0f * ImGui::GetStyle().FramePadding.x;
   return (needed <= field_width) ? spec.format : spec.narrow_format;
}

/// change per pixel when an arrow is dragged: the field's own drag speed, or for a slider a 200 pixel sweep of its range
float dragSpeed(const NumberSpec& spec)
{
   constexpr float slider_sweep_pixels = 200.0f;
   return spec.slider ? (spec.max_value - spec.min_value) / slider_sweep_pixels : spec.speed;
}

/// what a stepper did this frame: whole steps from clicks, or pixels the mouse moved up while an arrow is held
struct StepperInput
{
   float steps = 0.0f;
   float drag_pixels = 0.0f;
};

/// draws one arrow button of a stepper, pointing up or down. Held and moved up or down, it reports the movement
/// instead of repeating its step.
bool stepButton(const char* id, const ImVec2& pos, const ImVec2& size, bool up, ImDrawFlags corner, float& drag_pixels)
{
   ImGui::SetCursorScreenPos(pos);
   bool clicked = ImGui::InvisibleButton(id, size);
   const bool hovered = ImGui::IsItemHovered();
   const bool held = ImGui::IsItemActive();
   ImGuiStorage* storage = ImGui::GetStateStorage();
   const ImGuiID dragging_id = ImGui::GetItemID();
   bool dragging = held && storage->GetBool(dragging_id, false);
   if (held && !dragging && (std::abs(ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f).y) >= stepper_drag_threshold))
   {
      dragging = true;
   }
   storage->SetBool(dragging_id, dragging);
   if (dragging)
   {
      clicked = false;
      drag_pixels = -ImGui::GetIO().MouseDelta.y;
      ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
   }
   if (hovered || held)
   {
      stepper_hovered_frame = ImGui::GetFrameCount();
   }
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImVec2 max{pos.x + size.x, pos.y + size.y};
   const ImVec4& fill = held ? theme::colors().field_active : (hovered ? theme::colors().field_hovered : theme::colors().field_background);
   draw->AddRectFilled(pos, max, theme::color(fill), ImGui::GetStyle().FrameRounding, corner);
   const float half = ImGui::GetFrameHeight() * stepper_arrow_share * 0.5f;
   const ImVec2 center{(pos.x + max.x) * 0.5f, (pos.y + max.y) * 0.5f};
   const float tip = up ? -half * 0.5f : half * 0.5f;
   const ImU32 ink = theme::color((hovered || held) ? theme::colors().text : theme::colors().text_dim);
   draw->AddTriangleFilled({center.x - half, center.y - tip}, {center.x + half, center.y - tip}, {center.x, center.y + tip}, ink);
   return clicked;
}

/// draws a pair of step arrows of the field height at the cursor.
StepperInput stepper()
{
   const ImVec2 pos = ImGui::GetCursorScreenPos();
   const float height = ImGui::GetFrameHeight();
   const ImVec2 size{std::round(height * stepper_width_share), std::floor(height * 0.5f)};
   StepperInput input;
   ImGui::BeginGroup();
   ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
   if (stepButton("##up", pos, size, true, ImDrawFlags_RoundCornersTopRight, input.drag_pixels))
   {
      input.steps = 1.0f;
   }
   if (stepButton("##down", {pos.x, pos.y + height - size.y}, size, false, ImDrawFlags_RoundCornersBottomRight, input.drag_pixels))
   {
      input.steps = -1.0f;
   }
   ImGui::PopItemFlag();
   ImGui::EndGroup();
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
   {
      ImGui::SetTooltip(
         "Click to step, hold to repeat, hold and drag up or down to change smoothly.\nShift: ten times faster, Ctrl: a tenth."
      );
   }
   return input;
}

void drawBadgeSymbol(ImDrawList* draw, const ImVec2& min, const ImVec2& max, BooleanMode mode, ImU32 ink)
{
   const float inset = theme::px(badge_inset);
   const float stroke = theme::px(badge_stroke);
   const ImVec2 center{(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
   const float half = (max.x - min.x) * 0.5f - inset;
   switch (mode)
   {
      case BooleanMode::Union:
         draw->AddLine({center.x - half, center.y}, {center.x + half, center.y}, ink, stroke);
         draw->AddLine({center.x, center.y - half}, {center.x, center.y + half}, ink, stroke);
         break;
      case BooleanMode::Subtract:
         draw->AddLine({center.x - half, center.y}, {center.x + half, center.y}, ink, stroke);
         break;
      case BooleanMode::Intersect:
      {
         // The set intersection sign: an arch open at the bottom.
         const float radius = half * arch_width_share;
         const float top = center.y - half + radius;
         draw->PathArcTo({center.x, top}, radius, std::numbers::pi_v<float>, 2.0f * std::numbers::pi_v<float>);
         draw->PathLineTo({center.x + radius, center.y + half});
         draw->PathStroke(ink, ImDrawFlags_None, stroke);
         draw->AddLine({center.x - radius, top}, {center.x - radius, center.y + half}, ink, stroke);
         break;
      }
   }
}
}  // namespace

ImVec4 modeColor(BooleanMode mode)
{
   switch (mode)
   {
      case BooleanMode::Union:
         return theme::colors().op_add;
      case BooleanMode::Subtract:
         return theme::colors().op_subtract;
      case BooleanMode::Intersect:
         return theme::colors().op_intersect;
   }
   return theme::colors().text;
}

const char* modeName(BooleanMode mode)
{
   switch (mode)
   {
      case BooleanMode::Union:
         return "Add";
      case BooleanMode::Subtract:
         return "Subtract";
      case BooleanMode::Intersect:
         return "Intersect";
   }
   return "";
}

bool operationBadge(const char* id, BooleanMode mode, bool is_base)
{
   const float size = theme::px(badge_size);
   const ImVec2 min = ImGui::GetCursorScreenPos();
   const float row_height = ImGui::GetFrameHeight();
   const ImVec2 top_left{min.x, min.y + (row_height - size) * 0.5f};
   const ImVec2 bottom_right{top_left.x + size, top_left.y + size};
   ImDrawList* draw = ImGui::GetWindowDrawList();
   if (is_base)
   {
      // An anchor without a box: an empty outlined box read as an unticked checkbox.
      ImGui::Dummy({size, row_height});
      const ImVec2 icon_size = ImGui::CalcTextSize(ICON_FA_ANCHOR);
      draw->AddText(
         {top_left.x + (size - icon_size.x) * 0.5f, min.y + (row_height - icon_size.y) * 0.5f},
         theme::color(theme::colors().text_dim),
         ICON_FA_ANCHOR
      );
      return false;
   }
   const bool clicked = ImGui::InvisibleButton(id, {size, row_height});
   const bool hovered = ImGui::IsItemHovered();
   const ImVec4 tint = modeColor(mode);
   draw->AddRectFilled(top_left, bottom_right, theme::color(tint, hovered ? 1.0f : 0.85f), theme::px(badge_rounding));
   drawBadgeSymbol(draw, top_left, bottom_right, mode, theme::color(theme::colors().badge_symbol));
   return clicked;
}

namespace
{
/// \brief returns the width of a mode button's badge and name, without the frame padding.
float modeContentWidth(BooleanMode mode)
{
   return theme::px(badge_size) + ImGui::GetStyle().ItemInnerSpacing.x + ImGui::CalcTextSize(modeName(mode)).x;
}
}  // namespace

bool modeButton(BooleanMode mode, bool active, float width)
{
   const ImGuiStyle& style = ImGui::GetStyle();
   const float badge = theme::px(badge_size);
   const char* name = modeName(mode);
   const float content_width = modeContentWidth(mode);
   const ImVec2 size{std::max(width, content_width + 2.0f * style.FramePadding.x), ImGui::GetFrameHeight()};

   const ImVec4 tint = modeColor(mode);
   ImGui::PushStyleColor(ImGuiCol_Button, active ? ImVec4{tint.x, tint.y, tint.z, active_mode_alpha} : theme::colors().field_background);
   ImGui::PushID(name);
   const bool clicked = ImGui::Button("##mode", size);
   ImGui::PopID();
   ImGui::PopStyleColor();

   const ImVec2 min = ImGui::GetItemRectMin();
   const float left = min.x + (size.x - content_width) * 0.5f;
   const ImVec2 badge_min{left, min.y + (size.y - badge) * 0.5f};
   const ImVec2 badge_max{badge_min.x + badge, badge_min.y + badge};
   ImDrawList* draw = ImGui::GetWindowDrawList();
   draw->AddRectFilled(badge_min, badge_max, theme::color(tint, active ? 1.0f : inactive_badge_alpha), theme::px(badge_rounding));
   drawBadgeSymbol(draw, badge_min, badge_max, mode, theme::color(theme::colors().badge_symbol));
   draw->AddText(
      {badge_max.x + style.ItemInnerSpacing.x, min.y + style.FramePadding.y},
      theme::color(active ? theme::colors().text : theme::colors().text_dim),
      name
   );
   return clicked;
}

std::optional<BooleanMode> modeButtonRow(BooleanMode active, const std::string& guide_prefix)
{
   constexpr std::array modes{BooleanMode::Union, BooleanMode::Subtract, BooleanMode::Intersect};
   const ImGuiStyle& style = ImGui::GetStyle();
   const float spacing = style.ItemInnerSpacing.x;
   const float equal_width = (ImGui::GetContentRegionAvail().x - 2.0f * spacing) / 3.0f;
   const auto fitted_width = [&style](BooleanMode mode) { return modeContentWidth(mode) + 2.0f * style.FramePadding.x; };
   const bool equal_widths_fit = std::ranges::all_of(modes, [&](BooleanMode mode) { return fitted_width(mode) <= equal_width; });
   std::optional<BooleanMode> clicked;
   for (const BooleanMode mode : modes)
   {
      if (mode != modes.front())
      {
         if (equal_widths_fit)
         {
            ImGui::SameLine(0, spacing);
         }
         else
         {
            sameLineIfFits(fitted_width(mode), spacing);
         }
      }
      if (modeButton(mode, mode == active, equal_widths_fit ? equal_width : 0.0f))
      {
         clicked = mode;
      }
      if ((mode != active) && (mode != BooleanMode::Intersect))
      {
         guidemarks::item(guide_prefix + ((mode == BooleanMode::Subtract) ? "Subtract" : "Add"));
      }
   }
   return clicked;
}

void sameLineIfFits(float next_width, float spacing)
{
   ImGui::SameLine(0.0f, spacing);
   if (ImGui::GetContentRegionAvail().x < next_width)
   {
      ImGui::NewLine();
   }
}

float buttonWidth(const char* label)
{
   return ImGui::CalcTextSize(label, nullptr, true).x + 2.0f * ImGui::GetStyle().FramePadding.x;
}

void growDockedWindowToFitContents()
{
   const ImGuiWindow* window = ImGui::GetCurrentWindow();
   ImGuiDockNode* node = window->DockNode;
   if ((node == nullptr) || (node->ParentNode == nullptr) || (node->ParentNode->SplitAxis != ImGuiAxis_Y))
   {
      return;
   }
   // the contents measured last frame; the dock applies the new height in the next one
   const float missing = (window->ContentSize.y + 2.0f * window->WindowPadding.y) - window->InnerRect.GetHeight();
   if (missing > 0.5f)
   {
      node->SizeRef.y = node->Size.y + std::ceil(missing);
   }
}

void tooltip(const char* text)
{
   if ((stepper_hovered_frame != ImGui::GetFrameCount()) && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
   {
      ImGui::SetTooltip("%s", text);
   }
}

void setStepSnap(const StepSnap& snap)
{
   step_snap = snap;
}

const StepSnap& stepSnap()
{
   return step_snap;
}

bool numberValue(const char* id, float* values, int components, const NumberSpec& spec)
{
   const ImGuiStyle& style = ImGui::GetStyle();
   const float total = ImGui::CalcItemWidth();
   const float stepper_width = std::round(ImGui::GetFrameHeight() * stepper_width_share) + theme::px(stepper_gap);
   const float component_width = std::max(1.0f, (total - static_cast<float>(components - 1) * style.ItemInnerSpacing.x) / components);
   const float field_width = std::max(1.0f, component_width - stepper_width);
   bool changed = false;
   ImGui::BeginGroup();
   ImGui::PushID(id);
   for (int i = 0; i < components; ++i)
   {
      ImGui::PushID(i);
      if (i > 0)
      {
         ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
      }
      ImGui::SetNextItemWidth(field_width);
      float& value = values[i];
      const char* format = fittingFormat(spec, value, field_width);
      changed = (spec.slider
                    ? ImGui::SliderFloat("##v", &value, spec.min_value, spec.max_value, format, ImGuiSliderFlags_AlwaysClamp)
                    : ImGui::DragFloat("##v", &value, spec.speed, spec.min_value, spec.max_value, format, ImGuiSliderFlags_AlwaysClamp)) ||
                changed;
      ImGui::SameLine(0.0f, theme::px(stepper_gap));
      const StepperInput input = stepper();
      if ((input.steps != 0.0f) || (input.drag_pixels != 0.0f))
      {
         const ImGuiIO& io = ImGui::GetIO();
         const float factor = io.KeyShift ? fast_step_factor : (io.KeyCtrl ? fine_step_factor : 1.0f);
         const float change = (input.steps * spec.step) + (input.drag_pixels * dragSpeed(spec));
         value = std::clamp(value + change * factor, spec.min_value, spec.max_value);
         changed = true;
      }
      ImGui::PopID();
   }
   ImGui::PopID();
   ImGui::EndGroup();
   return changed;
}

void rowLabel(const char* label)
{
   const float available = ImGui::GetContentRegionAvail().x;
   const float label_width = std::clamp(available * label_share, theme::px(min_label_width), theme::px(max_label_width));
   const float start = ImGui::GetCursorPosX();
   ImGui::AlignTextToFramePadding();
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().text_dim);
   ImGui::TextUnformatted(label);
   ImGui::PopStyleColor();
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && (ImGui::CalcTextSize(label).x > label_width))
   {
      ImGui::SetTooltip("%s", label);
   }
   ImGui::SameLine(start + label_width);
   ImGui::SetNextItemWidth(-FLT_MIN);
}

bool lengthField(
   const char* label,
   float* millimetres,
   int components,
   DisplayUnit unit,
   float min_mm,
   float max_mm,
   float step_mm,
   const char* zero_name
)
{
   rowLabel(label);
   return lengthValue((std::string("##") + label).c_str(), millimetres, components, unit, min_mm, max_mm, step_mm, zero_name);
}

bool lengthValue(
   const char* id,
   float* millimetres,
   int components,
   DisplayUnit unit,
   float min_mm,
   float max_mm,
   float step_mm,
   const char* zero_name
)
{
   const float per_unit = static_cast<float>(millimetresPerUnit(unit));
   float shown[3] = {};
   for (int i = 0; i < components; ++i)
   {
      shown[i] = millimetres[i] / per_unit;
   }
   // The open ends of a range stay at the float limits instead of being scaled.
   const float shown_min = (min_mm > -FLT_MAX) ? (min_mm / per_unit) : -FLT_MAX;
   const float shown_max = (max_mm < FLT_MAX) ? (max_mm / per_unit) : FLT_MAX;
   NumberSpec number;
   number.format = lengthFormat(unit);
   number.narrow_format = lengthNumberFormat(unit);
   number.speed = length_speed_mm / per_unit;
   number.step = stepSize(ParameterUnit::Length, min_mm, max_mm, step_mm, step_snap) / per_unit;
   number.min_value = shown_min;
   number.max_value = shown_max;
   number.zero_name = zero_name;
   const bool changed = numberValue(id, shown, components, number);
   if (changed)
   {
      for (int i = 0; i < components; ++i)
      {
         millimetres[i] = shown[i] * per_unit;
      }
   }
   return changed;
}

bool textParameter(const ParameterSpec& spec, std::string& text)
{
   constexpr float text_rows = 3.0f;
   ImGui::PushID(spec.name.c_str());
   rowLabel(spec.label.empty() ? spec.name.c_str() : spec.label.c_str());
   const bool changed = ImGui::InputTextMultiline(
      "##text", &text, {-FLT_MIN, ImGui::GetTextLineHeight() * text_rows + ImGui::GetStyle().FramePadding.y * 2.0f}
   );
   tooltip("The text, in the font Inter Bold. Enter starts a new line.");
   ImGui::PopID();
   return changed;
}

bool parameter(const ParameterSpec& spec, glm::vec3& value, DisplayUnit unit)
{
   const char* label = spec.label.empty() ? spec.name.c_str() : spec.label.c_str();
   const char* zero_name = spec.zero_name.empty() ? nullptr : spec.zero_name.c_str();
   const int components = componentCount(spec.type);
   bool changed = false;
   ImGui::PushID(spec.name.c_str());
   if (spec.type == ParameterType::Bool)
   {
      rowLabel(label);
      bool checked = (value.x != 0.0f);
      changed = ImGui::Checkbox("##value", &checked);
      value.x = checked ? 1.0f : 0.0f;
   }
   else if ((spec.unit == ParameterUnit::Color) && (components == 3))
   {
      rowLabel(label);
      changed = ImGui::ColorEdit3("##value", &value.x, ImGuiColorEditFlags_Float);
   }
   else if (!spec.choices.empty())
   {
      rowLabel(label);
      const auto chosen = std::clamp(static_cast<int>(value.x), 0, static_cast<int>(spec.choices.size()) - 1);
      if (ImGui::BeginCombo("##value", spec.choices[chosen].c_str()))
      {
         for (int i = 0; i < static_cast<int>(spec.choices.size()); ++i)
         {
            if (ImGui::Selectable(spec.choices[i].c_str(), i == chosen) && (i != chosen))
            {
               value.x = static_cast<float>(i);
               changed = true;
            }
         }
         ImGui::EndCombo();
      }
   }
   else if (spec.unit == ParameterUnit::Length)
   {
      const float min_mm = std::isfinite(spec.min_value) ? spec.min_value : -FLT_MAX;
      const float max_mm = std::isfinite(spec.max_value) ? spec.max_value : FLT_MAX;
      changed = lengthField(label, &value.x, components, unit, min_mm, max_mm, spec.step, zero_name);
   }
   else
   {
      NumberSpec number;
      number.speed = scalar_speed;
      number.step = stepSize(spec, step_snap);
      number.min_value = finiteOr(spec.min_value, -FLT_MAX);
      number.max_value = finiteOr(spec.max_value, FLT_MAX);
      number.zero_name = zero_name;
      if (spec.unit == ParameterUnit::Angle)
      {
         number.speed = angle_speed_degrees;
         number.format = "%.1f\xc2\xb0";
      }
      else if (spec.unit == ParameterUnit::Count)
      {
         number.speed = count_speed;
         number.format = "%.0f";
      }
      rowLabel(label);
      changed = numberValue("##value", &value.x, components, number);
      if (changed && (spec.unit == ParameterUnit::Count))
      {
         for (int i = 0; i < components; ++i)
         {
            value[i] = std::round(value[i]);
         }
      }
   }
   if ((stepper_hovered_frame != ImGui::GetFrameCount()) && ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
   {
      ImGui::SetTooltip("%s\n%s\nDrag to change, Ctrl+click to type.", label, rangeText(spec, unit).c_str());
   }
   ImGui::PopID();
   if (changed)
   {
      value = clampToSpec(spec, value);
   }
   return changed;
}

namespace
{
bool toggleButton(const char* label, bool active, const ImVec2& size)
{
   if (active)
   {
      ImGui::PushStyleColor(ImGuiCol_Button, theme::colors().accent);
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::colors().accent_hovered);
      ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::colors().accent_active);
   }
   const bool clicked = ImGui::Button(label, size);
   if (active)
   {
      ImGui::PopStyleColor(3);
   }
   return clicked;
}
}  // namespace

bool toolButton(const char* icon, bool active, const char* tooltip_text)
{
   const float size = ImGui::GetFrameHeight();
   const bool clicked = toggleButton(icon, active, {size, size});
   tooltip(tooltip_text);
   return clicked;
}

bool labelledToolButton(const char* icon, const char* name, bool active)
{
   if (name[0] == 0)
   {
      const float size = ImGui::GetFrameHeight();
      return toggleButton(icon, active, {size, size});
   }
   const std::string label = std::string(icon) + " " + name;
   return toggleButton(label.c_str(), active, {0, ImGui::GetFrameHeight()});
}

void fittedText(const std::string& text)
{
   const ImVec2 size = ImGui::CalcTextSize(text.c_str());
   const float available = ImGui::GetContentRegionAvail().x;
   const ImVec2 min = ImGui::GetCursorScreenPos();
   const float height = std::max(size.y, ImGui::GetFrameHeight());
   ImGui::Dummy({available, height});
   const ImVec2 text_min{min.x, min.y + (height - size.y) * 0.5f};
   const ImVec2 text_max{min.x + available, text_min.y + size.y};
   ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
   ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), text_min, text_max, text_max.x, text_max.x, text.c_str(), nullptr, &size);
   ImGui::PopStyleColor();
   if ((size.x > available) && ImGui::IsItemHovered())
   {
      ImGui::SetTooltip("%s", text.c_str());
   }
}

void placeDialog(float width, float height)
{
   const ImGuiViewport* main = ImGui::GetMainViewport();
   ImGui::SetNextWindowPos(main->GetCenter(), ImGuiCond_FirstUseEver, {0.5f, 0.5f});
   ImGui::SetNextWindowSize({theme::px(width), theme::px(height)}, ImGuiCond_FirstUseEver);
}

void sectionHeading(const char* text)
{
   ImGui::Spacing();
   ImGui::PushFont(theme::boldFont());
   ImGui::SeparatorText(text);
   ImGui::PopFont();
}
}  // namespace widgets
