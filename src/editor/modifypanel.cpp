#include "editor/modifypanel.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>
#include <imgui_stdlib.h>
#include <cctype>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/stackrules.h"
#include "editor/editorextensions.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
const char* const stack_payload = "STACK_ENTRY";

// the mode already shows as the Add/Subtract/Intersect buttons, so the dropdown names only the blend style
std::string blendLabel(const NodeType& operation)
{
   auto label = operation.blend;
   if (!label.empty())
   {
      label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
   }
   return label;
}
constexpr float rotation_speed_degrees = 0.5f;
constexpr float scale_speed = 0.005f;
constexpr float min_scale = 0.001f;
constexpr float max_scale = 1000.0f;
constexpr float max_stack_rows = 8.0f;
constexpr float mode_button_alpha = 0.35f;
constexpr float lift_line_thickness = 2.0f;
constexpr float problem_banner_alpha = 0.85f;

/// \brief returns the index of the modifier that lifts a profile into a solid, or -1.
int liftIndex(const SceneObject& object, const NodeLibrary& library)
{
   for (std::size_t i = 0; i < object.modifiers.size(); ++i)
   {
      const NodeType* type = library.find(object.modifiers[i].type_id);
      if ((type != nullptr) && type->isLift())
      {
         return static_cast<int>(i);
      }
   }
   return -1;
}

/// \brief explains in plain words why a modifier cannot go at an insert position.
std::string refusalReason(const SceneObject& object, const NodeLibrary& library, const NodeType& modifier, int position)
{
   if (modifier.isLift())
   {
      return (liftIndex(object, library) >= 0) ? "This shape already has a modifier that makes it a solid."
                                               : "Extrude, Revolve and Sweep work on 2D profiles only.";
   }
   if (spaceAt(object, library, position) == StackSpace::Profile2d)
   {
      return "Below the lift the shape is still 2D: only 2D modifiers fit here. Select an entry above the lift to add 3D modifiers.";
   }
   return "This is a 2D modifier: it works only below the lift of a 2D profile.";
}

void drawMissingType(const NodeInstance& instance)
{
   ImGui::PushStyleColor(ImGuiCol_Text, theme::warning);
   ImGui::TextWrapped(
      ICON_FA_TRIANGLE_EXCLAMATION "  Node type \"%s\" is not in the library. Its values are kept as they are.", instance.type_id.c_str()
   );
   ImGui::PopStyleColor();
}
}  // namespace

void ModifyPanel::draw(EditorContext& context)
{
   if (!ImGui::Begin(panel_names::modify))
   {
      ImGui::End();
      return;
   }
   drawToolOptions(context);
   SceneObject* object = context.document.scene().find(context.document.primary());
   if (object == nullptr)
   {
      _object_id = -1;
      ImGui::TextDisabled("Nothing selected.");
      ImGui::TextWrapped("Select an object in the viewport or in the Scene list, or create one in the Create panel.");
      ImGui::End();
      return;
   }
   if (object->id != _object_id)
   {
      // A newly selected object opens at its base, so a fresh primitive shows its own values right away.
      _object_id = object->id;
      _stack_index = -1;
   }
   if (_stack_index >= static_cast<int>(object->modifiers.size()))
   {
      _stack_index = static_cast<int>(object->modifiers.size()) - 1;
   }
   if (context.document.selection().size() > 1)
   {
      ImGui::TextDisabled("%d objects selected; showing the last one.", static_cast<int>(context.document.selection().size()));
   }

   drawName(context, *object);
   drawOperation(context, *object);
   drawStackProblem(context, *object);
   drawModifierList(context, *object);
   drawStack(context, *object);
   // The stack can change while it is drawn (delete, reorder), so the object is looked up again.
   object = context.document.scene().find(_object_id);
   if (object != nullptr)
   {
      drawStackEntryValues(context, *object);
      drawTransform(context, *object);
      if (object->kind == SceneObject::Kind::Shape)
      {
         drawMaterial(context, *object);
      }
   }
   ImGui::End();
}

void ModifyPanel::drawName(EditorContext& context, SceneObject& object)
{
   ImGui::PushFont(theme::titleFont());
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::InputText("##name", &object.name))
   {
      context.document.touch();
   }
   ImGui::PopFont();
   widgets::tooltip("Object name");
}

void ModifyPanel::drawOperation(EditorContext& context, SceneObject& object)
{
   widgets::sectionHeading("Operation");
   const bool is_base = scenecommands::isBase(context.document.scene(), object.id);
   const BooleanMode current = scenecommands::operationMode(object, context.library);
   const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
   const float width = (ImGui::GetContentRegionAvail().x - 2.0f * spacing) / 3.0f;
   for (const BooleanMode mode : {BooleanMode::Union, BooleanMode::Subtract, BooleanMode::Intersect})
   {
      if (mode != BooleanMode::Union)
      {
         ImGui::SameLine(0, spacing);
      }
      const bool active = (mode == current);
      const ImVec4 tint = widgets::modeColor(mode);
      ImGui::PushStyleColor(ImGuiCol_Button, active ? ImVec4{tint.x, tint.y, tint.z, mode_button_alpha} : theme::field_background);
      ImGui::PushStyleColor(ImGuiCol_Text, active ? theme::text : theme::text_dim);
      const char* icon = (mode == BooleanMode::Union)
                            ? ICON_FA_CIRCLE_PLUS
                            : ((mode == BooleanMode::Subtract) ? ICON_FA_CIRCLE_MINUS : ICON_FA_CIRCLE_HALF_STROKE);
      const std::string label = std::string(icon) + " " + widgets::modeName(mode);
      if (ImGui::Button(label.c_str(), {width, 0}) && !active)
      {
         scenecommands::setOperationMode(object, context.library, mode);
         context.document.touch();
      }
      ImGui::PopStyleColor(2);
   }
   if (is_base)
   {
      ImGui::PushStyleColor(ImGuiCol_Text, theme::text_dim);
      ImGui::TextWrapped(ICON_FA_CIRCLE_INFO
                         "  This is the base of its group: the objects below it combine with it. "
                         "Its own operation counts once something is above it.");
      ImGui::PopStyleColor();
   }

   const NodeType* operation = context.library.find(object.operation.type_id);
   const auto styles = context.library.operationsFor(current);
   widgets::rowLabel("Blend");
   const auto current_label = (operation != nullptr) ? blendLabel(*operation) : object.operation.type_id;
   if (ImGui::BeginCombo("##blend", current_label.c_str()))
   {
      for (const NodeType* style : styles)
      {
         if (ImGui::Selectable(blendLabel(*style).c_str(), style == operation))
         {
            scenecommands::setOperation(object, context.library, *style);
            context.document.touch();
         }
      }
      ImGui::EndCombo();
   }
   widgets::tooltip("How the edge between this object and the ones above it looks: sharp, smooth (a fillet) or chamfered.");
   ImGui::PushID("operation");
   drawValues(context, object.operation);
   ImGui::PopID();
}

void ModifyPanel::drawModifierList(EditorContext& context, SceneObject& object)
{
   widgets::sectionHeading("Modifier Stack");
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (ImGui::BeginCombo("##modifier_list", ICON_FA_PLUS "  Modifier List", ImGuiComboFlags_HeightLarge))
   {
      std::map<std::string, std::vector<const NodeType*>> by_category;
      for (const NodeType* type : context.library.ofKind(NodeKind::Modifier))
      {
         by_category[type->category.empty() ? "Other" : type->category].push_back(type);
      }
      for (const auto& [category, types] : by_category)
      {
         ImGui::SeparatorText(category.c_str());
         for (const NodeType* type : types)
         {
            const int position = _stack_index + 1;
            const bool allowed = canInsertModifier(object, context.library, *type, position);
            if (!allowed)
            {
               // Shown greyed rather than hidden, so people learn where a modifier would fit.
               ImGui::BeginDisabled();
               ImGui::Selectable(type->name.c_str());
               ImGui::EndDisabled();
               if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
               {
                  ImGui::SetTooltip("%s", refusalReason(object, context.library, *type, position).c_str());
               }
               continue;
            }
            if (ImGui::Selectable(type->name.c_str()))
            {
               // As in 3ds Max, a new modifier goes directly above the selected stack entry.
               const int index = _stack_index + 1;
               object.modifiers.insert(object.modifiers.begin() + index, NodeInstance::fromType(*type));
               _stack_index = index;
               context.document.touch();
            }
         }
      }
      ImGui::EndCombo();
   }
   widgets::tooltip(
      "Adds a modifier above the selected stack entry. Modifiers bend, twist, repeat or shell the shape without changing it underneath."
   );
}

void ModifyPanel::drawStack(EditorContext& context, SceneObject& object)
{
   const float row_height = ImGui::GetFrameHeight();
   const float rows = std::min(static_cast<float>(object.modifiers.size() + 1), max_stack_rows);
   std::optional<int> remove_index;
   std::optional<std::pair<int, int>> reorder;
   const int lift = liftIndex(object, context.library);

   ImGui::BeginChild("##stack", {0, rows * row_height + 2.0f * ImGui::GetStyle().WindowPadding.y}, ImGuiChildFlags_Borders);
   ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {ImGui::GetStyle().ItemSpacing.x, 0});
   for (int index = static_cast<int>(object.modifiers.size()) - 1; index >= -1; --index)
   {
      ImGui::PushID(index);
      const bool is_base = (index < 0);
      const ImVec2 row_start = ImGui::GetCursorScreenPos();
      if (ImGui::Selectable("##entry", _stack_index == index, ImGuiSelectableFlags_AllowOverlap, {0, row_height}))
      {
         _stack_index = index;
      }
      if (!is_base)
      {
         if (ImGui::BeginDragDropSource())
         {
            ImGui::SetDragDropPayload(stack_payload, &index, sizeof(index));
            const NodeType* type = context.library.find(object.modifiers[static_cast<std::size_t>(index)].type_id);
            ImGui::TextUnformatted((type != nullptr) ? type->name.c_str() : "Modifier");
            ImGui::EndDragDropSource();
         }
         if (ImGui::BeginDragDropTarget())
         {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(stack_payload))
            {
               reorder = std::pair{*static_cast<const int*>(payload->Data), index};
            }
            ImGui::EndDragDropTarget();
         }
      }
      if (ImGui::IsItemHovered())
      {
         context.hint =
            is_base ? "The base shape: select it to change the primitive's values" : "Drag to reorder the modifier | light bulb: on/off";
      }

      ImGui::SetCursorScreenPos(row_start);
      ImGui::PushStyleColor(ImGuiCol_Button, {0, 0, 0, 0});
      if (is_base)
      {
         ImGui::Dummy({row_height, row_height});
         ImGui::SameLine(0, 0);
         ImGui::AlignTextToFramePadding();
         if (object.kind == SceneObject::Kind::Group)
         {
            ImGui::Text(ICON_FA_FOLDER "  Group (%d objects)", static_cast<int>(object.children.size()));
         }
         else
         {
            const NodeType* type = context.library.find(object.shape.type_id);
            ImGui::Text(ICON_FA_CUBE "  %s", (type != nullptr) ? type->name.c_str() : object.shape.type_id.c_str());
         }
      }
      else
      {
         NodeInstance& modifier = object.modifiers[static_cast<std::size_t>(index)];
         ImGui::PushStyleColor(ImGuiCol_Text, modifier.enabled ? theme::warning : theme::text_faint);
         if (ImGui::Button(ICON_FA_LIGHTBULB, {row_height, row_height}))
         {
            modifier.enabled = !modifier.enabled;
            context.document.touch();
         }
         ImGui::PopStyleColor();
         widgets::tooltip(modifier.enabled ? "On: click to turn the modifier off" : "Off: click to turn the modifier on");
         ImGui::SameLine(0, 0);
         const NodeType* type = context.library.find(modifier.type_id);
         ImGui::AlignTextToFramePadding();
         ImGui::PushStyleColor(ImGuiCol_Text, modifier.enabled ? theme::text : theme::text_faint);
         ImGui::TextUnformatted((type != nullptr) ? type->name.c_str() : modifier.type_id.c_str());
         ImGui::PopStyleColor();
         ImGui::SameLine(ImGui::GetContentRegionMax().x - row_height);
         ImGui::PushStyleColor(ImGuiCol_Text, theme::text_dim);
         if (ImGui::Button(ICON_FA_TRASH_CAN, {row_height, row_height}))
         {
            remove_index = index;
         }
         ImGui::PopStyleColor();
         widgets::tooltip("Remove this modifier");
      }
      ImGui::PopStyleColor();
      if ((lift >= 0) && (index == lift))
      {
         // The line between a profile's 2D part and its solid part, so the order of the stack makes sense.
         ImDrawList* draw = ImGui::GetWindowDrawList();
         const float bottom = row_start.y + row_height;
         const float right = row_start.x + ImGui::GetContentRegionAvail().x;
         draw->AddLine({row_start.x, bottom}, {right, bottom}, theme::color(theme::accent), theme::px(lift_line_thickness));
         const char* label = "3D above / 2D below";
         const ImVec2 size = ImGui::CalcTextSize(label);
         const ImVec2 at{right - size.x - row_height - ImGui::GetStyle().ItemSpacing.x, bottom - size.y};
         draw->AddText(at, theme::color(theme::accent), label);
      }
      ImGui::SetCursorScreenPos({row_start.x, row_start.y + row_height});
      ImGui::Dummy({0, 0});
      ImGui::PopID();
   }
   ImGui::PopStyleVar();
   ImGui::EndChild();

   if (remove_index.has_value())
   {
      object.modifiers.erase(object.modifiers.begin() + *remove_index);
      _stack_index = std::min(_stack_index, static_cast<int>(object.modifiers.size()) - 1);
      context.document.touch();
   }
   else if (reorder.has_value() && (reorder->first != reorder->second))
   {
      NodeInstance moved = object.modifiers[static_cast<std::size_t>(reorder->first)];
      object.modifiers.erase(object.modifiers.begin() + reorder->first);
      object.modifiers.insert(object.modifiers.begin() + reorder->second, std::move(moved));
      _stack_index = reorder->second;
      context.document.touch();
   }
}

void ModifyPanel::drawStackEntryValues(EditorContext& context, SceneObject& object)
{
   if (_stack_index >= 0)
   {
      NodeInstance& modifier = object.modifiers[static_cast<std::size_t>(_stack_index)];
      const NodeType* type = context.library.find(modifier.type_id);
      widgets::sectionHeading((type != nullptr) ? type->name.c_str() : "Modifier");
      ImGui::PushID("modifier");
      ImGui::PushID(_stack_index);
      drawValues(context, modifier);
      ImGui::PopID();
      ImGui::PopID();
      return;
   }
   if (object.kind == SceneObject::Kind::Group)
   {
      return;
   }
   const NodeType* type = context.library.find(object.shape.type_id);
   widgets::sectionHeading((type != nullptr) ? type->name.c_str() : "Shape");
   ImGui::PushID("shape");
   drawValues(context, object.shape);
   ImGui::PopID();
}

bool ModifyPanel::drawValues(EditorContext& context, NodeInstance& instance)
{
   const NodeType* type = context.library.find(instance.type_id);
   if (type == nullptr)
   {
      drawMissingType(instance);
      return false;
   }
   if (instance.values.size() < type->parameters.size())
   {
      instance.values.resize(type->parameters.size(), glm::vec3(0.0f));
   }
   bool changed = false;
   for (std::size_t i = 0; i < type->parameters.size(); ++i)
   {
      if (widgets::parameter(type->parameters[i], instance.values[i], context.settings.display_unit))
      {
         changed = true;
      }
   }
   if (changed)
   {
      context.document.touch();
   }
   return changed;
}

void ModifyPanel::drawTransform(EditorContext& context, SceneObject& object)
{
   widgets::sectionHeading("Transform");
   Transform& transform = object.transform;
   bool changed = widgets::lengthField("Position", &transform.position.x, 3, context.settings.display_unit, -FLT_MAX, FLT_MAX);
   widgets::tooltip("Position relative to the parent group\nDrag to change, Ctrl+click to type.");
   widgets::rowLabel("Rotation");
   changed = ImGui::DragFloat3("##rotation", &transform.rotation_degrees.x, rotation_speed_degrees, 0.0f, 0.0f, "%.1f\xc2\xb0") || changed;
   widgets::tooltip("Rotation in degrees, applied around X, then Y, then Z");
   widgets::rowLabel("Scale");
   changed =
      ImGui::DragFloat3("##scale", &transform.scale.x, scale_speed, min_scale, max_scale, "%.3f", ImGuiSliderFlags_AlwaysClamp) || changed;
   widgets::tooltip(
      "Scale factor per axis; 1 is the original size.\nUneven scaling makes distances inexact, so prefer the shape's own size values."
   );
   if (changed)
   {
      context.document.touch();
   }
}

void ModifyPanel::drawMaterial(EditorContext& context, SceneObject& object)
{
   widgets::sectionHeading("Material");
   Material& material = object.material;
   widgets::rowLabel("Colour");
   bool changed = ImGui::ColorEdit3("##color", &material.color.x);
   widgets::rowLabel("Roughness");
   changed = ImGui::SliderFloat("##roughness", &material.roughness, 0.0f, 1.0f, "%.2f") || changed;
   widgets::tooltip("0 is mirror-smooth, 1 is fully matte");
   widgets::rowLabel("Metallic");
   changed = ImGui::SliderFloat("##metallic", &material.metallic, 0.0f, 1.0f, "%.2f") || changed;
   widgets::tooltip("0 is plastic or paint, 1 is bare metal");
   if (changed)
   {
      context.document.touch();
   }
}

void ModifyPanel::drawToolOptions(EditorContext& context)
{
   if ((context.extensions == nullptr) || context.active_tool.empty())
   {
      return;
   }
   const ViewportToolExtension* tool = context.extensions->findTool(context.active_tool);
   if (tool == nullptr)
   {
      return;
   }
   widgets::sectionHeading((tool->icon + "  " + tool->name).c_str());
   if (tool->draw_options)
   {
      tool->draw_options(context);
   }
   if (ImGui::Button(ICON_FA_XMARK "  Stop tool"))
   {
      context.active_tool.clear();
   }
   widgets::tooltip("Ends the tool and goes back to selecting (Esc or right-click in the viewport)");
   ImGui::Separator();
}

void ModifyPanel::drawStackProblem(EditorContext& context, const SceneObject& object)
{
   const std::string problem = stackProblem(object, context.library);
   if (problem.empty())
   {
      return;
   }
   ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::color(theme::danger, problem_banner_alpha));
   ImGui::BeginChild("##stack_problem", {0, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
   ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_WHITE);
   ImGui::TextWrapped(ICON_FA_TRIANGLE_EXCLAMATION "  %s", problem.c_str());
   ImGui::PopStyleColor();
   ImGui::EndChild();
   ImGui::PopStyleColor();
}
