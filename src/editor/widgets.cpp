#include "editor/widgets.h"

#include <IconsFontAwesome6.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

#include "editor/theme.h"

namespace widgets
{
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

StepSnap step_snap;
int stepper_hovered_frame = -1;

constexpr float badge_size = 16.0f;
constexpr float badge_rounding = 3.0f;
constexpr float badge_stroke = 2.0f;
constexpr float badge_inset = 4.0f;
// The arch of the intersect sign is a little narrower than the plus and minus.
constexpr float arch_width_share = 0.75f;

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
   if (spec.narrow_format == nullptr)
   {
      return spec.format;
   }
   char text[64];
   std::snprintf(text, sizeof(text), spec.format, value);
   const float needed = ImGui::CalcTextSize(text).x + 2.0f * ImGui::GetStyle().FramePadding.x;
   return (needed <= field_width) ? spec.format : spec.narrow_format;
}

/// draws one arrow button of a stepper, pointing up or down.
bool stepButton(const char* id, const ImVec2& pos, const ImVec2& size, bool up, ImDrawFlags corner)
{
   ImGui::SetCursorScreenPos(pos);
   const bool clicked = ImGui::InvisibleButton(id, size);
   const bool hovered = ImGui::IsItemHovered();
   const bool held = ImGui::IsItemActive();
   if (hovered || held)
   {
      stepper_hovered_frame = ImGui::GetFrameCount();
   }
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const ImVec2 max{pos.x + size.x, pos.y + size.y};
   const ImVec4& fill = held ? theme::field_active : (hovered ? theme::field_hovered : theme::field_background);
   draw->AddRectFilled(pos, max, theme::color(fill), ImGui::GetStyle().FrameRounding, corner);
   const float half = ImGui::GetFrameHeight() * stepper_arrow_share * 0.5f;
   const ImVec2 center{(pos.x + max.x) * 0.5f, (pos.y + max.y) * 0.5f};
   const float tip = up ? -half * 0.5f : half * 0.5f;
   const ImU32 ink = theme::color((hovered || held) ? theme::text : theme::text_dim);
   draw->AddTriangleFilled({center.x - half, center.y - tip}, {center.x + half, center.y - tip}, {center.x, center.y + tip}, ink);
   return clicked;
}

/// draws a pair of step arrows of the field height at the cursor; returns +1, -1 or 0 for this frame.
float stepper()
{
   const ImVec2 pos = ImGui::GetCursorScreenPos();
   const float height = ImGui::GetFrameHeight();
   const ImVec2 size{std::round(height * stepper_width_share), std::floor(height * 0.5f)};
   float direction = 0.0f;
   ImGui::BeginGroup();
   ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
   if (stepButton("##up", pos, size, true, ImDrawFlags_RoundCornersTopRight))
   {
      direction = 1.0f;
   }
   if (stepButton("##down", {pos.x, pos.y + height - size.y}, size, false, ImDrawFlags_RoundCornersBottomRight))
   {
      direction = -1.0f;
   }
   ImGui::PopItemFlag();
   ImGui::EndGroup();
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem))
   {
      ImGui::SetTooltip("Click to step, hold to repeat.\nShift: ten steps, Ctrl: a tenth of a step.");
   }
   return direction;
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
         return theme::op_add;
      case BooleanMode::Subtract:
         return theme::op_subtract;
      case BooleanMode::Intersect:
         return theme::op_intersect;
   }
   return theme::text;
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
   const bool clicked = ImGui::InvisibleButton(id, {size, row_height});
   const bool hovered = ImGui::IsItemHovered();
   ImDrawList* draw = ImGui::GetWindowDrawList();
   if (is_base)
   {
      // The base has nothing to combine with, so it shows an outline instead of a symbol. The outline turns amber
      // when the base carries Subtract or Intersect, which has no effect in that place.
      const bool ignored = (mode != BooleanMode::Union);
      const ImVec4 ink = ignored ? theme::warning : theme::text_faint;
      const float alpha = hovered ? 1.0f : (ignored ? 0.95f : 0.6f);
      draw->AddRect(top_left, bottom_right, theme::color(ink, alpha), theme::px(badge_rounding), 0, theme::px(badge_stroke));
      return clicked;
   }
   const ImVec4 tint = modeColor(mode);
   draw->AddRectFilled(top_left, bottom_right, theme::color(tint, hovered ? 1.0f : 0.85f), theme::px(badge_rounding));
   drawBadgeSymbol(draw, top_left, bottom_right, mode, IM_COL32(16, 18, 22, 255));
   return clicked;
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
      const float direction = stepper();
      if (direction != 0.0f)
      {
         const ImGuiIO& io = ImGui::GetIO();
         const float factor = io.KeyShift ? fast_step_factor : (io.KeyCtrl ? fine_step_factor : 1.0f);
         value = std::clamp(value + direction * spec.step * factor, spec.min_value, spec.max_value);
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
   ImGui::PushStyleColor(ImGuiCol_Text, theme::text_dim);
   ImGui::TextUnformatted(label);
   ImGui::PopStyleColor();
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && (ImGui::CalcTextSize(label).x > label_width))
   {
      ImGui::SetTooltip("%s", label);
   }
   ImGui::SameLine(start + label_width);
   ImGui::SetNextItemWidth(-FLT_MIN);
}

bool lengthField(const char* label, float* millimetres, int components, DisplayUnit unit, float min_mm, float max_mm, float step_mm)
{
   rowLabel(label);
   return lengthValue((std::string("##") + label).c_str(), millimetres, components, unit, min_mm, max_mm, step_mm);
}

bool lengthValue(const char* id, float* millimetres, int components, DisplayUnit unit, float min_mm, float max_mm, float step_mm)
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

bool parameter(const ParameterSpec& spec, glm::vec3& value, DisplayUnit unit)
{
   const char* label = spec.label.empty() ? spec.name.c_str() : spec.label.c_str();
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
   else if (spec.unit == ParameterUnit::Length)
   {
      const float min_mm = std::isfinite(spec.min_value) ? spec.min_value : -FLT_MAX;
      const float max_mm = std::isfinite(spec.max_value) ? spec.max_value : FLT_MAX;
      changed = lengthField(label, &value.x, components, unit, min_mm, max_mm, spec.step);
   }
   else
   {
      NumberSpec number;
      number.speed = scalar_speed;
      number.step = stepSize(spec, step_snap);
      number.min_value = finiteOr(spec.min_value, -FLT_MAX);
      number.max_value = finiteOr(spec.max_value, FLT_MAX);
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

bool toolButton(const char* icon, bool active, const char* tooltip_text)
{
   if (active)
   {
      ImGui::PushStyleColor(ImGuiCol_Button, theme::accent);
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::accent_hovered);
      ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::accent_active);
   }
   const float size = ImGui::GetFrameHeight();
   const bool clicked = ImGui::Button(icon, {size, size});
   if (active)
   {
      ImGui::PopStyleColor(3);
   }
   tooltip(tooltip_text);
   return clicked;
}

void sectionHeading(const char* text)
{
   ImGui::Spacing();
   ImGui::PushFont(theme::boldFont());
   ImGui::SeparatorText(text);
   ImGui::PopFont();
}
}  // namespace widgets
