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
      // The base has nothing to combine with, so it shows a faint outline instead of a symbol.
      draw->AddRect(top_left, bottom_right, theme::color(theme::text_faint, hovered ? 1.0f : 0.6f), theme::px(badge_rounding));
      return clicked;
   }
   const ImVec4 tint = modeColor(mode);
   draw->AddRectFilled(top_left, bottom_right, theme::color(tint, hovered ? 1.0f : 0.85f), theme::px(badge_rounding));
   drawBadgeSymbol(draw, top_left, bottom_right, mode, IM_COL32(16, 18, 22, 255));
   return clicked;
}

void tooltip(const char* text)
{
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
   {
      ImGui::SetTooltip("%s", text);
   }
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

bool lengthField(const char* label, float* millimetres, int components, DisplayUnit unit, float min_mm, float max_mm)
{
   rowLabel(label);
   return lengthValue((std::string("##") + label).c_str(), millimetres, components, unit, min_mm, max_mm);
}

bool lengthValue(const char* id, float* millimetres, int components, DisplayUnit unit, float min_mm, float max_mm)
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
   const bool changed = ImGui::DragScalarN(
      id,
      ImGuiDataType_Float,
      shown,
      components,
      length_speed_mm / per_unit,
      &shown_min,
      &shown_max,
      lengthFormat(unit),
      ImGuiSliderFlags_AlwaysClamp
   );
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
      changed = lengthField(label, &value.x, components, unit, min_mm, max_mm);
   }
   else
   {
      float speed = scalar_speed;
      const char* format = "%.3f";
      if (spec.unit == ParameterUnit::Angle)
      {
         speed = angle_speed_degrees;
         format = "%.1f\xc2\xb0";
      }
      else if (spec.unit == ParameterUnit::Count)
      {
         speed = count_speed;
         format = "%.0f";
      }
      const float min_value = finiteOr(spec.min_value, -FLT_MAX);
      const float max_value = finiteOr(spec.max_value, FLT_MAX);
      rowLabel(label);
      changed = ImGui::DragScalarN(
         "##value", ImGuiDataType_Float, &value.x, components, speed, &min_value, &max_value, format, ImGuiSliderFlags_AlwaysClamp
      );
      if (changed && (spec.unit == ParameterUnit::Count))
      {
         for (int i = 0; i < components; ++i)
         {
            value[i] = std::round(value[i]);
         }
      }
   }
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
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
