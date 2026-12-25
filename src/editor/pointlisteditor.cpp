#include "editor/pointlisteditor.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <string>

#include "core/outlinecurve.h"
#include "core/outlinetangents.h"
#include "editor/outlineediting.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float max_visible_rows = 10.0f;
constexpr float number_column_width = 24.0f;

/// \brief the button that switches Edit points on and off, highlighted while it runs.
void drawEditPointsButton(EditorContext& context)
{
   const bool active = (context.active_tool == outlineediting::edit_points_tool_id);
   if (active)
   {
      ImGui::PushStyleColor(ImGuiCol_Button, theme::colors().accent);
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::colors().accent_hovered);
   }
   if (ImGui::Button(ICON_FA_DRAW_POLYGON "  Edit points in the viewport", {-FLT_MIN, 0}))
   {
      context.active_tool = active ? std::string() : std::string(outlineediting::edit_points_tool_id);
   }
   if (active)
   {
      ImGui::PopStyleColor(2);
   }
   widgets::tooltip("Show the points as handles on the model: drag to move, click the outline between two points to add one");
}

/// \brief one row: the point's number (click to pick it), x and y, smooth or not, and the corner rounding.
bool drawRow(EditorContext& context, std::vector<glm::vec3>& points, int index)
{
   glm::vec3& point = points[static_cast<std::size_t>(index)];
   const DisplayUnit unit = context.settings.display_unit;
   bool changed = false;
   ImGui::TableNextRow();
   ImGui::PushID(index);
   ImGui::TableNextColumn();
   ImGui::AlignTextToFramePadding();
   const std::string number = std::to_string(index + 1);
   if (ImGui::Selectable(number.c_str(), context.outline_point == index))
   {
      context.outline_point = index;
   }
   ImGui::TableNextColumn();
   ImGui::SetNextItemWidth(-FLT_MIN);
   changed = widgets::lengthValue("##position", &point.x, 2, unit, -FLT_MAX, FLT_MAX) || changed;
   widgets::tooltip("Position on the outline's plane (for Revolve: distance from the axis, height)\nDrag to change, Ctrl+click to type.");
   // Editing a handle row picks it too, as editing any other row does.
   if (changed || ImGui::IsItemActivated())
   {
      context.outline_point = index;
   }
   ImGui::TableNextColumn();
   if (point.z == outlinecurve::handle)
   {
      ImGui::TextDisabled("B");
      ImGui::TableNextColumn();
      if (ImGui::SmallButton("Corner"))
      {
         point.z = 0;
         context.outline_point = index;
         changed = true;
      }
      widgets::tooltip("Convert this Bezier handle to a corner");
      ImGui::PopID();
      return changed;
   }
   const bool tangents = outlinetangents::hasTangents(points, index);
   bool smooth = outlinecurve::isSmooth(point);
   if (ImGui::Checkbox("##smooth", &smooth))
   {
      point.z = smooth ? outlinecurve::smooth : 0.0f;
      if (smooth)
      {
         outlinetangents::alignTangents(points, index);
      }
      changed = true;
   }
   widgets::tooltip(
      tangents ? "Smooth: the point's two tangent handles stay in line, so the outline passes through it without a kink.\n"
                 "Off: each handle moves on its own and the outline can turn a corner here."
               : "Smooth: the outline passes through this point without a corner; a run of smooth points is one smooth curve.\n"
                 "Off: a corner, sharp or rounded by the radius next to it."
   );
   ImGui::TableNextColumn();
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (tangents)
   {
      ImGui::AlignTextToFramePadding();
      ImGui::TextDisabled("handles");
      widgets::tooltip("The blue handles next to this point set the outline's direction; drag them in the viewport.");
   }
   else if (smooth)
   {
      ImGui::AlignTextToFramePadding();
      ImGui::TextDisabled("smooth");
   }
   else
   {
      changed = widgets::lengthValue("##rounding", &point.z, 1, unit, 0.0f, FLT_MAX) || changed;
      widgets::tooltip(
         "Corner rounding: the radius of the arc that replaces this corner (0: sharp). The arc lies inside the corner,\n"
         "so a large radius pulls the outline away from the point; use Smooth to pass through it."
      );
   }
   if (changed || ImGui::IsItemActivated())
   {
      context.outline_point = index;
   }
   ImGui::PopID();
   return changed;
}

/// \brief Tangent handles on or off for the picked point; half the row wide.
bool drawTangentButton(EditorContext& context, std::vector<glm::vec3>& points)
{
   const int picked = context.outline_point;
   const int count = static_cast<int>(points.size());
   const bool point = (picked >= 0) && (picked < count) && (points[static_cast<std::size_t>(picked)].z != outlinecurve::handle);
   const bool has = point && outlinetangents::hasTangents(points, picked);
   const float width = 0.5f * (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemInnerSpacing.x);
   bool changed = false;
   ImGui::BeginDisabled(!point);
   if (ImGui::Button(has ? ICON_FA_BEZIER_CURVE "  Remove handles" : ICON_FA_BEZIER_CURVE "  Tangent handles", {width, 0}))
   {
      const int index = has ? outlinetangents::removeTangents(points, picked) : outlinetangents::addTangents(points, picked);
      if (index >= 0)
      {
         context.outline_point = index;
         context.active_tool = outlineediting::edit_points_tool_id;
         changed = true;
      }
   }
   ImGui::EndDisabled();
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
   {
      ImGui::SetTooltip(
         has ? "Remove the picked point's tangent handles: its edges turn straight again and it becomes a corner."
             : "Give the picked point two tangent handles in line (needs room for up to four list entries).\n"
               "Drag a handle in the viewport to bend the outline there; Smooth keeps both handles in line."
      );
   }
   return changed;
}

/// \brief Add, Delete, Up and Down, for the picked point (Add without one appends after the last point).
bool drawListButtons(EditorContext& context, std::vector<glm::vec3>& points)
{
   const int count = static_cast<int>(points.size());
   const int picked = context.outline_point;
   const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
   const float width = (ImGui::GetContentRegionAvail().x - 3.0f * spacing) / 4.0f;
   bool changed = false;

   ImGui::BeginDisabled(count >= max_list_points);
   if (ImGui::Button(ICON_FA_PLUS "  Add", {width, 0}))
   {
      const int index = outlineediting::insertAfter(points, (picked >= 0) ? picked : (count - 1));
      context.outline_point = index;
      changed = (index >= 0);
   }
   ImGui::EndDisabled();
   widgets::tooltip("Add a point halfway between the picked point and the next one");

   ImGui::SameLine(0, spacing);
   ImGui::BeginDisabled((picked < 0) || (count <= min_list_points));
   if (ImGui::Button(ICON_FA_TRASH "  Delete", {width, 0}) && outlineediting::remove(points, picked))
   {
      context.outline_point = std::min(picked, static_cast<int>(points.size()) - 1);
      changed = true;
   }
   ImGui::EndDisabled();
   widgets::tooltip("Remove the picked point (an outline keeps at least 3)");

   ImGui::SameLine(0, spacing);
   ImGui::BeginDisabled(picked <= 0);
   if (ImGui::Button(ICON_FA_ARROW_UP "  Up", {width, 0}))
   {
      context.outline_point = outlineediting::moveInOrder(points, picked, -1);
      changed = true;
   }
   ImGui::EndDisabled();
   widgets::tooltip("Move the picked point one place earlier in the outline");

   ImGui::SameLine(0, spacing);
   ImGui::BeginDisabled((picked < 0) || (picked >= count - 1));
   if (ImGui::Button(ICON_FA_ARROW_DOWN "  Down", {width, 0}))
   {
      context.outline_point = outlineediting::moveInOrder(points, picked, 1);
      changed = true;
   }
   ImGui::EndDisabled();
   widgets::tooltip("Move the picked point one place later in the outline");
   ImGui::BeginDisabled(changed);
   changed = drawTangentButton(context, points) || changed;
   ImGui::SameLine(0, spacing);
   const bool valid = !changed && picked >= 0 && picked < count && count + 2 <= max_list_points &&
                      points[picked].z != outlinecurve::handle && points[(picked + 1) % count].z != outlinecurve::handle;
   ImGui::BeginDisabled(!valid);
   if (ImGui::Button("Bezier to next point", {-FLT_MIN, 0}) && valid)
   {
      const glm::vec2 a(points[picked]), b(points[(picked + 1) % count]);
      points.insert(
         points.begin() + picked + 1,
         {glm::vec3((2.0f * a + b) / 3.0f, outlinecurve::handle), glm::vec3((a + 2.0f * b) / 3.0f, outlinecurve::handle)}
      );
      context.outline_point = picked + 1;
      context.active_tool = outlineediting::edit_points_tool_id;
      changed = true;
   }
   ImGui::EndDisabled();
   if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled))
   {
      ImGui::SetTooltip("Pick a corner, then drag the two blue handles to bend its outgoing edge.");
   }
   ImGui::EndDisabled();
   return changed;
}
}  // namespace

namespace pointlisteditor
{
bool draw(EditorContext& context, const ParameterSpec& spec, std::vector<glm::vec3>& points)
{
   ImGui::PushID(spec.name.c_str());
   drawEditPointsButton(context);
   if (context.outline_point >= static_cast<int>(points.size()))
   {
      context.outline_point = -1;
   }

   bool changed = false;
   const float row_height = ImGui::GetFrameHeightWithSpacing();
   const float rows = std::min(static_cast<float>(points.size()) + 1.0f, max_visible_rows);
   const ImGuiTableFlags flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
   if (ImGui::BeginTable("##points", 4, flags, {0.0f, rows * row_height}))
   {
      ImGui::TableSetupScrollFreeze(0, 1);
      ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, theme::px(number_column_width));
      ImGui::TableSetupColumn("X, Y", ImGuiTableColumnFlags_WidthStretch, 2.0f);
      ImGui::TableSetupColumn("Smooth", ImGuiTableColumnFlags_WidthFixed);
      ImGui::TableSetupColumn("Rounding", ImGuiTableColumnFlags_WidthStretch, 1.0f);
      ImGui::TableHeadersRow();
      for (int i = 0; i < static_cast<int>(points.size()); ++i)
      {
         changed = drawRow(context, points, i) || changed;
      }
      ImGui::EndTable();
   }
   changed = drawListButtons(context, points) || changed;
   ImGui::TextDisabled(
      "%d of %d points. The outline closes from the last point back to the first.", static_cast<int>(points.size()), max_list_points
   );
   ImGui::PopID();
   return changed;
}
}  // namespace pointlisteditor
