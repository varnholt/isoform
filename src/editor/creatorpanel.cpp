#include "editor/creatorpanel.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <utility>

#include "core/nodefile.h"
#include "editor/guidemarks.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr const char* discard_popup = "Unsaved Creator changes";
constexpr const char* delete_popup = "Delete from the Creator";
constexpr const char* picture_id = "creator_preview";
constexpr const char* first_shape = "box";
constexpr const char* first_material = "basic";
constexpr int material_pixels = 256;
constexpr float picture_side = 260.0f;
constexpr float side_by_side_width = 760.0f;  // narrower panels put the picture above the form
constexpr float code_height = 320.0f;         // of the code field in a narrow panel, which scrolls as a whole
constexpr float infinite = std::numeric_limits<float>::infinity();
constexpr float turn_per_pixel = 0.01f;
constexpr float farthest_zoom = 0.4f;
constexpr float closest_zoom = 4.0f;
constexpr double typing_pause = 0.4;  // seconds without a change before the code is compiled
constexpr std::size_t undo_steps = 100;

const char* unitName(const ParameterSpec& spec, DisplayUnit unit)
{
   switch (spec.unit)
   {
      case ParameterUnit::Length:
         return unitSuffix(unit);
      case ParameterUnit::Angle:
         return "degrees";
      case ParameterUnit::Count:
         return "whole number";
      case ParameterUnit::Color:
         return "colour";
      case ParameterUnit::Scalar:
         break;
   }
   return (spec.type == ParameterType::Bool) ? "on / off" : "number";
}

/// \brief true for parameters with a range the user can set: not colours, switches, lists or named choices.
bool hasRange(const ParameterSpec& spec)
{
   return !isListType(spec.type) && (spec.type != ParameterType::Bool) && (spec.unit != ParameterUnit::Color) && spec.choices.empty();
}

/// \brief a number field over the whole cell, in the unit the user sees.
bool numberCell(const char* id, const ParameterSpec& spec, float* values, int components, float low, float high, DisplayUnit unit)
{
   const float field_min = std::isfinite(low) ? low : -FLT_MAX;
   const float field_max = std::isfinite(high) ? high : FLT_MAX;
   ImGui::SetNextItemWidth(-FLT_MIN);
   if (spec.unit == ParameterUnit::Length)
   {
      return widgets::lengthValue(id, values, components, unit, field_min, field_max, spec.step);
   }
   widgets::NumberSpec number;
   number.format = (spec.unit == ParameterUnit::Count) ? "%.0f" : "%.3g";
   number.step = stepSize(spec, widgets::stepSnap());
   number.speed = 0.1f * number.step;
   number.min_value = field_min;
   number.max_value = field_max;
   return widgets::numberValue(id, values, components, number);
}

/// \brief a limit that may be missing: a button that adds it, or its field with a button that takes it away.
void limitCell(const char* id, const ParameterSpec& spec, float& limit, float missing, float first, float low, float high, DisplayUnit unit)
{
   ImGui::PushID(id);
   if (limit == missing)
   {
      if (ImGui::Button((missing == 0.0f) ? "Auto" : "None", {-FLT_MIN, 0}))
      {
         limit = std::clamp(first, low, high);
      }
      widgets::tooltip((missing == 0.0f) ? "Click to set how far one click of the arrows goes" : "No limit. Click to set one.");
   }
   else
   {
      const float remove_width = ImGui::GetFrameHeight();
      ImGui::BeginGroup();
      const float field = ImGui::GetContentRegionAvail().x - remove_width - ImGui::GetStyle().ItemInnerSpacing.x;
      ImGui::BeginChild("##field", {std::max(field, 1.0f), ImGui::GetFrameHeight()});
      numberCell("##limit", spec, &limit, 1, low, high, unit);
      ImGui::EndChild();
      ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
      if (ImGui::Button(ICON_FA_XMARK, {remove_width, 0}))
      {
         limit = missing;
      }
      widgets::tooltip("Take this setting away");
      ImGui::EndGroup();
   }
   ImGui::PopID();
}

bool contains(const std::string& text, const std::string& part)
{
   const auto same = [](char a, char b)
   { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); };
   return std::search(text.begin(), text.end(), part.begin(), part.end(), same) != text.end();
}

const std::string& labelOf(const ParameterSpec& spec)
{
   return spec.label.empty() ? spec.name : spec.label;
}

/// \brief one value drawing with the mouse can set: a length, or a component of one with several.
struct LengthChoice
{
   ParameterTarget target;
   std::string label;
};

std::vector<LengthChoice> lengthChoices(const NodeType& type)
{
   constexpr const char* components[] = {" X", " Y", " Z"};
   std::vector<LengthChoice> choices;
   for (std::size_t i = 0; i < type.parameters.size(); ++i)
   {
      const auto& spec = type.parameters[i];
      if ((spec.unit != ParameterUnit::Length) || isListType(spec.type))
      {
         continue;
      }
      const int count = componentCount(spec.type);
      for (int component = 0; component < count; ++component)
      {
         choices.push_back({{static_cast<int>(i), component}, labelOf(spec) + ((count > 1) ? components[component] : "")});
      }
   }
   return choices;
}

bool sameTarget(const ParameterTarget& a, const ParameterTarget& b)
{
   return (a.parameter == b.parameter) && (a.component == b.component);
}

/// \brief a list to pick the value a drawing step sets. A step of a built-in node may set several; they stay until another
/// one is picked.
void targetCombo(const char* id, std::vector<ParameterTarget>& targets, const std::vector<LengthChoice>& choices)
{
   std::string shown;
   for (const auto& choice : choices)
   {
      if (std::ranges::any_of(targets, [&](const auto& target) { return sameTarget(target, choice.target); }))
      {
         shown += (shown.empty() ? "" : " and ") + choice.label;
      }
   }
   if (!ImGui::BeginCombo(id, shown.c_str()))
   {
      return;
   }
   for (std::size_t i = 0; i < choices.size(); ++i)
   {
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::Selectable(choices[i].label.c_str(), (targets.size() == 1) && sameTarget(targets.front(), choices[i].target)))
      {
         targets = {choices[i].target};
      }
      ImGui::PopID();
   }
   ImGui::EndCombo();
}

const char* stepText(CreationStepKind kind)
{
   switch (kind)
   {
      case CreationStepKind::Base:
         return "two corners";
      case CreationStepKind::Radius:
         return "distance from the centre";
      case CreationStepKind::Diameter:
         return "twice the distance from the centre";
      case CreationStepKind::Ring:
         return "distance from the circle";
      case CreationStepKind::Height:
         return "height above the floor";
      case CreationStepKind::Length:
         return "mouse moved up or down";
   }
   return "";
}

ImTextureID textureId(unsigned int texture)
{
   return static_cast<ImTextureID>(static_cast<std::intptr_t>(texture));
}

std::vector<const NodeType*> startingPoints(const NodeLibrary& library, NodeKind kind)
{
   auto types = library.offered(kind);
   // the user's own first, each part keeps its order
   std::ranges::stable_partition(types, [](const NodeType* type) { return nodefile::isUserNode(*type); });
   return types;
}
}  // namespace

bool CreatorPanel::isBusy() const
{
   return !_drawing.empty() || (_text != _drawn);
}

bool CreatorPanel::isFocused() const
{
   return _focused;
}

bool CreatorPanel::hasUnsavedChanges() const
{
   return _text != _kept_text;
}

const std::string& CreatorPanel::name() const
{
   return _draft.name;
}

std::string CreatorPanel::saveProblem() const
{
   if (!_problem.empty())
   {
      return _problem;
   }
   if (_drawn != _text)
   {
      return "Checking the code...";
   }
   return _messages.empty() ? std::string() : std::string("The code has an error. It can be saved once that is fixed.");
}

void CreatorPanel::setStatus(const std::string& text, bool is_error)
{
   _status = text;
   _status_is_error = is_error;
   _status_for = nodefile::write(_draft);
}

void CreatorPanel::start(const EditorContext& context, NodeKind kind, const std::string& id)
{
   const NodeType* source = context.library.find(id);
   if ((source == nullptr) || (source->kind != kind))
   {
      return;
   }
   _draft = *source;
   _source_name = source->name;
   if (!nodefile::isUserNode(*source))
   {
      _draft.name = "My " + source->name;
      _draft.category = (kind == NodeKind::Material) ? "My Materials" : "My Shapes";
   }
   _text = nodefile::write(_draft);
   _kept = _draft;
   _kept_text = _text;
   _settled = _draft;
   _settled_text = _text;
   _seen_text = _text;
   _undo.clear();
   _redo.clear();
   _status.clear();
   _picture_note.clear();
   _problem.clear();
   _messages.clear();
   _drawing.clear();
   _drawn.clear();
   _changed_at = 0.0;
   _turn = {};
   // the last picture shows something else
   _shape_tile.clear();
   _material_picture.clear();
}

void CreatorPanel::dropChanges()
{
   _draft = _kept;
   _text = _kept_text;
}

void CreatorPanel::requestStart(const EditorContext& context, NodeKind kind, const std::string& id)
{
   if (!hasUnsavedChanges())
   {
      start(context, kind, id);
      return;
   }
   _wanted_kind = kind;
   _wanted_id = id;
   _ask_to_discard = true;
}

void CreatorPanel::keepForUndo()
{
   if (_text != _seen_text)
   {
      _seen_text = _text;
      _changed_at = ImGui::GetTime();
   }
   // a drag of a field or a burst of typing is one step
   if ((_text == _settled_text) || ImGui::IsMouseDown(ImGuiMouseButton_Left) || (ImGui::GetTime() - _changed_at < typing_pause))
   {
      return;
   }
   _undo.push_back(std::exchange(_settled, _draft));
   _settled_text = _text;
   _redo.clear();
   if (_undo.size() > undo_steps)
   {
      _undo.pop_front();
   }
}

void CreatorPanel::stepBack(std::deque<NodeType>& from, std::deque<NodeType>& to)
{
   if (from.empty())
   {
      return;
   }
   to.push_back(_draft);
   // saving in between gave the node its file; an older state still belongs to it
   const auto id = _draft.id;
   const auto origin = _draft.origin;
   _draft = std::move(from.back());
   from.pop_back();
   _draft.id = id;
   _draft.origin = origin;
   _settled = _draft;
   _settled_text = nodefile::write(_draft);
   _seen_text = _settled_text;
}

void CreatorPanel::drawDiscardPrompt(EditorContext& context)
{
   if (std::exchange(_ask_to_discard, false))
   {
      ImGui::OpenPopup(discard_popup);
   }
   if (!ImGui::BeginPopupModal(discard_popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
   {
      return;
   }
   ImGui::Text("%s has changes that are not saved.", _draft.name.c_str());
   if (ImGui::Button("Drop the changes"))
   {
      start(context, _wanted_kind, _wanted_id);
      ImGui::CloseCurrentPopup();
   }
   ImGui::SameLine();
   if (ImGui::Button("Keep editing") || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
}

void CreatorPanel::drawStart(EditorContext& context)
{
   widgets::rowLabel("Make a");
   for (const auto& [kind, label, first] :
        {std::tuple{NodeKind::Primitive, ICON_FA_SHAPES "  Shape", first_shape},
         std::tuple{NodeKind::Material, ICON_FA_PALETTE "  Material", first_material}})
   {
      const bool active = (_draft.kind == kind);
      ImGui::PushStyleColor(ImGuiCol_Button, active ? theme::colors().accent : theme::colors().field_background);
      if (ImGui::Button(label) && !active)
      {
         requestStart(context, kind, first);
      }
      ImGui::PopStyleColor();
      ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
   }
   ImGui::NewLine();
   widgets::rowLabel("Start from");
   if (ImGui::BeginCombo("##start", _source_name.c_str(), ImGuiComboFlags_HeightLargest))
   {
      drawStartList(context);
      ImGui::EndCombo();
   }
   widgets::rowLabel("Name");
   ImGui::InputText("##name", &_draft.name);
   widgets::rowLabel("Category");
   ImGui::InputText("##category", &_draft.category);
   widgets::tooltip("The heading it is listed under");
}

void CreatorPanel::drawStartList(EditorContext& context)
{
   if (ImGui::IsWindowAppearing())
   {
      _filter.clear();
      ImGui::SetKeyboardFocusHere();
   }
   ImGui::SetNextItemWidth(-FLT_MIN);
   ImGui::InputTextWithHint("##filter", ICON_FA_MAGNIFYING_GLASS "  Search", &_filter);
   std::string heading;
   for (const NodeType* type : startingPoints(context.library, _draft.kind))
   {
      if (!contains(type->name, _filter) && !contains(type->category, _filter))
      {
         continue;
      }
      const bool own = nodefile::isUserNode(*type);
      const std::string group = own ? "Your own (saving updates them)" : (type->category.empty() ? "Other" : type->category);
      if (group != heading)
      {
         heading = group;
         ImGui::SeparatorText(heading.c_str());
      }
      ImGui::PushID(type->id.c_str());
      if (ImGui::Selectable(type->name.c_str(), type->name == _source_name))
      {
         requestStart(context, type->kind, type->id);
      }
      ImGui::PopID();
   }
   if (heading.empty())
   {
      ImGui::TextDisabled("Nothing found");
   }
}

void CreatorPanel::drawParameters(EditorContext& context)
{
   if (_draft.parameters.empty())
   {
      ImGui::TextDisabled("It has no parameters.");
      drawAddParameter();
      return;
   }
   const auto unit = context.settings.display_unit;
   if (!ImGui::BeginTable("##parameters", 6, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_PadOuterX))
   {
      return;
   }
   ImGui::TableSetupColumn("Label", 0, 1.3f);
   ImGui::TableSetupColumn("Default", 0, 1.5f);
   ImGui::TableSetupColumn("Minimum", 0, 1.0f);
   ImGui::TableSetupColumn("Maximum", 0, 1.0f);
   ImGui::TableSetupColumn("Arrow step", 0, 1.0f);
   ImGui::TableSetupColumn("##menu", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFrameHeight());
   ImGui::TableHeadersRow();
   int menu = -1;
   for (std::size_t i = 0; i < _draft.parameters.size(); ++i)
   {
      auto& spec = _draft.parameters[i];
      ImGui::PushID(spec.name.c_str());
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::InputTextWithHint("##label", spec.name.c_str(), &spec.label);
      widgets::tooltip((std::string("Called ") + spec.name + " in the code, a " + unitName(spec, unit)).c_str());

      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-FLT_MIN);
      if (spec.type == ParameterType::Text)
      {
         ImGui::InputText("##default", &spec.default_text);
      }
      else if (isListType(spec.type))
      {
         ImGui::TextDisabled("Drawn in the viewport");
         widgets::tooltip("Its points are changed on the shape itself, in the Properties panel.");
      }
      else if (spec.type == ParameterType::Bool)
      {
         bool on = (spec.default_value.x != 0.0f);
         ImGui::Checkbox("##default", &on);
         spec.default_value.x = on ? 1.0f : 0.0f;
      }
      else if (spec.unit == ParameterUnit::Color)
      {
         ImGui::ColorEdit3("##default", &spec.default_value.x, ImGuiColorEditFlags_NoInputs);
      }
      else if (!spec.choices.empty())
      {
         int chosen = std::clamp(static_cast<int>(spec.default_value.x), 0, static_cast<int>(spec.choices.size()) - 1);
         if (ImGui::BeginCombo("##default", spec.choices[static_cast<std::size_t>(chosen)].c_str()))
         {
            for (int choice = 0; choice < static_cast<int>(spec.choices.size()); ++choice)
            {
               if (ImGui::Selectable(spec.choices[static_cast<std::size_t>(choice)].c_str(), choice == chosen))
               {
                  spec.default_value.x = static_cast<float>(choice);
               }
            }
            ImGui::EndCombo();
         }
      }
      else
      {
         numberCell("##default", spec, &spec.default_value.x, componentCount(spec.type), spec.min_value, spec.max_value, unit);
      }

      if (hasRange(spec))
      {
         const float largest = std::max({spec.default_value.x, spec.default_value.y, spec.default_value.z});
         ImGui::TableNextColumn();
         limitCell("min", spec, spec.min_value, -infinite, 0.0f, -infinite, spec.max_value, unit);
         ImGui::TableNextColumn();
         limitCell("max", spec, spec.max_value, infinite, 2.0f * std::max(largest, 0.5f), spec.min_value, infinite, unit);
         ImGui::TableNextColumn();
         constexpr float smallest_step = 0.001f;
         limitCell("step", spec, spec.step, 0.0f, stepSize(spec, {}), smallest_step, infinite, unit);
         // a tighter range takes the default along
         spec.default_value = clampToSpec(spec, spec.default_value);
      }
      ImGui::TableSetColumnIndex(5);
      if (ImGui::Button(ICON_FA_ELLIPSIS, {ImGui::GetFrameHeight(), 0}))
      {
         _new_name = spec.name;
         ImGui::OpenPopup("##parameter_menu");
      }
      widgets::tooltip("Rename it in the code, move it or remove it");
      if (ImGui::IsPopupOpen("##parameter_menu"))
      {
         menu = static_cast<int>(i);
      }
      ImGui::PopID();
      if (menu == static_cast<int>(i))
      {
         ImGui::PushID(spec.name.c_str());
         const auto names = _draft.parameters.size();
         const auto name = spec.name;
         drawParameterMenu(menu);
         ImGui::PopID();
         if ((_draft.parameters.size() != names) || (_draft.parameters[i].name != name))
         {
            break;  // the list changed; the next frame draws the new one
         }
      }
   }
   ImGui::EndTable();
   drawAddParameter();
}

void CreatorPanel::drawParameterMenu(int index)
{
   if (!ImGui::BeginPopup("##parameter_menu"))
   {
      return;
   }
   ImGui::TextUnformatted("Name in the code");
   ImGui::SetNextItemWidth(theme::px(200.0f));
   const bool entered = ImGui::InputText("##code_name", &_new_name, ImGuiInputTextFlags_EnterReturnsTrue);
   const bool same = (_new_name == _draft.parameters[static_cast<std::size_t>(index)].name);
   const auto problem = nodeedit::parameterNameProblem(_draft, _new_name, index);
   ImGui::SameLine();
   ImGui::BeginDisabled(same || !problem.empty());
   const bool rename = ImGui::Button("Rename");
   ImGui::EndDisabled();
   if (!problem.empty())
   {
      ImGui::PushTextWrapPos(theme::px(300.0f));
      ImGui::TextColored(theme::colors().danger, "%s", problem.c_str());
      ImGui::PopTextWrapPos();
   }
   else if (!same && nodefile::isUserNode(_draft))
   {
      ImGui::PushTextWrapPos(theme::px(300.0f));
      ImGui::TextDisabled("Saved scene files that use it know the old name: there this value goes back to its default.");
      ImGui::PopTextWrapPos();
   }
   ImGui::Separator();
   const bool up = ImGui::MenuItem(ICON_FA_ARROW_UP "  Move up", nullptr, false, index > 0);
   const bool down =
      ImGui::MenuItem(ICON_FA_ARROW_DOWN "  Move down", nullptr, false, index + 1 < static_cast<int>(_draft.parameters.size()));
   const bool remove = ImGui::MenuItem(ICON_FA_TRASH "  Remove");
   if ((rename || entered) && !same && problem.empty())
   {
      nodeedit::renameParameter(_draft, index, _new_name);
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
   if (up || down)
   {
      nodeedit::moveParameter(_draft, index, up ? (index - 1) : (index + 1));
   }
   else if (remove)
   {
      nodeedit::removeParameter(_draft, index);
   }
}

void CreatorPanel::drawAddParameter()
{
   if (ImGui::Button(ICON_FA_PLUS "  Add parameter"))
   {
      _new_name.clear();
      _new_template = 0;
      ImGui::OpenPopup("##add_parameter");
   }
   if (!ImGui::BeginPopup("##add_parameter"))
   {
      return;
   }
   const auto& templates = nodeedit::parameterTemplates();
   const auto& chosen = templates[static_cast<std::size_t>(_new_template)];
   if (ImGui::IsWindowAppearing())
   {
      ImGui::SetKeyboardFocusHere();
   }
   ImGui::SetNextItemWidth(theme::px(200.0f));
   const bool entered = ImGui::InputTextWithHint("Name in the code", "wall", &_new_name, ImGuiInputTextFlags_EnterReturnsTrue);
   ImGui::SetNextItemWidth(theme::px(200.0f));
   if (ImGui::BeginCombo("Kind", chosen.label))
   {
      for (std::size_t i = 0; i < templates.size(); ++i)
      {
         if (ImGui::Selectable(templates[i].label, static_cast<int>(i) == _new_template))
         {
            _new_template = static_cast<int>(i);
         }
      }
      ImGui::EndCombo();
   }
   const auto problem = nodeedit::parameterNameProblem(_draft, _new_name);
   ImGui::PushTextWrapPos(theme::px(320.0f));
   if (!problem.empty() && !_new_name.empty())
   {
      ImGui::TextColored(theme::colors().danger, "%s", problem.c_str());
   }
   else
   {
      ImGui::TextDisabled("It changes something once the code uses it by this name.");
   }
   ImGui::PopTextWrapPos();
   ImGui::BeginDisabled(!problem.empty());
   const bool add = ImGui::Button("Add");
   ImGui::EndDisabled();
   if ((add || entered) && problem.empty())
   {
      nodeedit::addParameter(_draft, templates[static_cast<std::size_t>(_new_template)].spec, _new_name);
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
}

void CreatorPanel::drawCreationSteps()
{
   widgets::sectionHeading("Drawing it with the mouse");
   const auto choices = lengthChoices(_draft);
   if (_draft.creation.empty())
   {
      ImGui::TextDisabled("One click places it at its default size.");
   }
   int removed = -1;
   bool changed = false;
   bool has_radius = false;
   const float remove_width = ImGui::GetFrameHeight();
   const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
   for (std::size_t i = 0; i < _draft.creation.size(); ++i)
   {
      auto& step = _draft.creation[i];
      ImGui::PushID(static_cast<int>(i));
      widgets::rowLabel((i == 0) ? "Press and drag" : "Move and click");
      const bool two = (step.kind == CreationStepKind::Base);
      const float width = ImGui::GetContentRegionAvail().x - remove_width - gap;
      const float field = (width - (two ? 2.0f : 1.0f) * gap) / (two ? 3.0f : 2.0f);
      ImGui::SetNextItemWidth(field);
      if (ImGui::BeginCombo("##kind", stepText(step.kind)))
      {
         for (const auto kind :
              {CreationStepKind::Base,
               CreationStepKind::Radius,
               CreationStepKind::Diameter,
               CreationStepKind::Ring,
               CreationStepKind::Height,
               CreationStepKind::Length})
         {
            const bool starts =
               (kind == CreationStepKind::Base) || (kind == CreationStepKind::Radius) || (kind == CreationStepKind::Diameter);
            const bool fits = (i == 0) ? starts : ((kind != CreationStepKind::Base) && ((kind != CreationStepKind::Ring) || has_radius));
            if (fits && ImGui::Selectable(stepText(kind), kind == step.kind) && (kind != step.kind))
            {
               step.kind = kind;
               step.second_targets = (kind == CreationStepKind::Base) ? step.targets : std::vector<ParameterTarget>();
               changed = true;
            }
         }
         ImGui::EndCombo();
      }
      widgets::tooltip("What the mouse measures in this step");
      ImGui::SameLine(0, gap);
      ImGui::SetNextItemWidth(field);
      targetCombo("##first", step.targets, choices);
      widgets::tooltip(two ? "The value across" : "The value it sets");
      if (two && (step.kind == CreationStepKind::Base))
      {
         ImGui::SameLine(0, gap);
         ImGui::SetNextItemWidth(field);
         targetCombo("##second", step.second_targets, choices);
         widgets::tooltip("The value in depth");
      }
      ImGui::SameLine(0, gap);
      if (ImGui::Button(ICON_FA_XMARK, {remove_width, 0}))
      {
         removed = static_cast<int>(i);
      }
      widgets::tooltip("Take this step away");
      has_radius = has_radius || (step.kind == CreationStepKind::Radius);
      ImGui::PopID();
   }
   if (removed >= 0)
   {
      _draft.creation.erase(_draft.creation.begin() + removed);
   }
   if (changed || (removed >= 0))
   {
      nodeedit::tidyCreation(_draft);
   }
   ImGui::BeginDisabled(choices.empty());
   if (ImGui::Button(ICON_FA_PLUS "  Add step"))
   {
      // the first length no step sets yet
      const auto is_set = [this](const LengthChoice& choice)
      {
         const auto same = [&](const ParameterTarget& target) { return sameTarget(target, choice.target); };
         return std::ranges::any_of(
            _draft.creation,
            [&](const CreationStep& step)
            { return std::ranges::any_of(step.targets, same) || std::ranges::any_of(step.second_targets, same); }
         );
      };
      const auto open = std::ranges::find_if_not(choices, is_set);
      CreationStep step;
      step.kind = _draft.creation.empty() ? CreationStepKind::Radius : CreationStepKind::Height;
      step.targets = {(open == choices.end()) ? choices.front().target : open->target};
      _draft.creation.push_back(step);
   }
   ImGui::EndDisabled();
   if (choices.empty())
   {
      ImGui::SetItemTooltip("Drawing sets lengths, and it has none");
   }
}

void CreatorPanel::drawForm(EditorContext& context)
{
   drawParameters(context);
   if (_draft.kind == NodeKind::Primitive)
   {
      drawCreationSteps();
   }
}

void CreatorPanel::drawMessages()
{
   if (_messages.empty() || !_problem.empty())
   {
      return;
   }
   ImGui::PushStyleColor(ImGuiCol_Text, theme::colors().danger);
   constexpr std::size_t shown = 3;
   for (std::size_t i = 0; i < std::min(_messages.size(), shown); ++i)
   {
      const auto& message = _messages[i];
      ImGui::PushID(static_cast<int>(i));
      if (message.line == 0)
      {
         ImGui::TextWrapped("%s", message.text.c_str());
      }
      else if (ImGui::Selectable((ICON_FA_CIRCLE_EXCLAMATION "  Line " + std::to_string(message.line) + ": " + message.text).c_str()))
      {
         _show_code = true;
         _code.goTo(message.line);
      }
      ImGui::PopID();
   }
   if (_messages.size() > shown)
   {
      ImGui::TextDisabled("and %d more", static_cast<int>(_messages.size() - shown));
   }
   ImGui::PopStyleColor();
}

std::optional<NodeType> CreatorPanel::save(EditorContext& context, bool as_copy)
{
   if (!saveProblem().empty())
   {
      return std::nullopt;
   }
   const bool update = nodefile::isUserNode(_draft) && !as_copy;
   NodeType node = update ? _draft : nodefile::copyOf(_draft, nodefile::freeId(_draft.name, context.library));
   std::string error;
   if (!nodefile::save(node, settingsFolder() / "nodes", error))
   {
      setStatus(error, true);
      context.log.add(LogWindow::Level::Error, "Creator: " + error);
      return std::nullopt;
   }
   _draft = node;
   _text = nodefile::write(node);
   _source_name = node.name;
   _kept = node;
   _kept_text = _text;
   _settled = node;
   _settled_text = _text;
   _seen_text = _text;
   const char* place = (node.kind == NodeKind::Material) ? "Materials" : (node.tags.empty() ? "Create" : "Parts");
   setStatus("Saved. You find it in the " + std::string(place) + " panel.", false);
   context.log.add(LogWindow::Level::Info, "Saved " + node.name + " to " + node.origin);
   return node;
}

void CreatorPanel::drawActions(EditorContext& context, Result& result)
{
   const bool own = nodefile::isUserNode(_draft);
   const bool changed = hasUnsavedChanges();
   const auto problem = saveProblem();
   drawMessages();

   ImGui::BeginDisabled(!problem.empty() || (own && !changed));
   ImGui::PushStyleColor(ImGuiCol_Button, theme::colors().accent);
   if (ImGui::Button(own ? ICON_FA_FLOPPY_DISK "  Save" : ICON_FA_FLOPPY_DISK "  Save as my own"))
   {
      result.saved = save(context);
   }
   ImGui::PopStyleColor();
   ImGui::EndDisabled();
   guidemarks::item("creator:save");
   widgets::tooltip("Ctrl+S");

   const bool material = (_draft.kind == NodeKind::Material);
   const char* use = material ? ICON_FA_PALETTE "  Put on selection" : ICON_FA_CUBE "  Add to scene";
   widgets::sameLineIfFits(widgets::buttonWidth(use));
   const bool nothing_selected = material && context.document.selection().empty();
   ImGui::BeginDisabled(!problem.empty() || nothing_selected);
   if (ImGui::Button(use))
   {
      if (!own || changed)
      {
         result.saved = save(context);
      }
      if ((own && !changed) || result.saved)
      {
         result.used_id = _draft.id;
      }
   }
   ImGui::EndDisabled();
   widgets::tooltip(
      nothing_selected
         ? "Select a shape in the scene first"
         : (material ? "Saves it if needed and gives it to the selected shapes" : "Saves it if needed and puts one into the scene")
   );
   if (own)
   {
      widgets::sameLineIfFits(widgets::buttonWidth("Save as another copy"));
      ImGui::BeginDisabled(!problem.empty());
      if (ImGui::Button("Save as another copy"))
      {
         result.saved = save(context, true);
      }
      ImGui::EndDisabled();
   }
   widgets::sameLineIfFits(widgets::buttonWidth(ICON_FA_ROTATE_LEFT));
   ImGui::BeginDisabled(_undo.empty());
   if (ImGui::Button(ICON_FA_ROTATE_LEFT))
   {
      stepBack(_undo, _redo);
   }
   ImGui::EndDisabled();
   widgets::tooltip("Undo (Ctrl+Z)");
   widgets::sameLineIfFits(widgets::buttonWidth(ICON_FA_ROTATE_RIGHT));
   ImGui::BeginDisabled(_redo.empty());
   if (ImGui::Button(ICON_FA_ROTATE_RIGHT))
   {
      stepBack(_redo, _undo);
   }
   ImGui::EndDisabled();
   widgets::tooltip("Redo (Ctrl+Y)");
   if (own)
   {
      widgets::sameLineIfFits(widgets::buttonWidth(ICON_FA_TRASH));
      if (ImGui::Button(ICON_FA_TRASH))
      {
         ImGui::OpenPopup(delete_popup);
      }
      widgets::tooltip("Delete it");
      drawDeletePrompt(context, result);
   }

   if (!_status.empty() && (_status_for == _text))
   {
      ImGui::PushStyleColor(ImGuiCol_Text, _status_is_error ? theme::colors().danger : theme::colors().success);
      ImGui::TextWrapped("%s", _status.c_str());
      ImGui::PopStyleColor();
   }
   else if (!problem.empty())
   {
      ImGui::PushStyleColor(ImGuiCol_Text, (_problem.empty() && _messages.empty()) ? theme::colors().text_dim : theme::colors().danger);
      ImGui::TextWrapped("%s", problem.c_str());
      ImGui::PopStyleColor();
   }
   else if (changed)
   {
      ImGui::TextDisabled("Not saved yet");
   }
}

void CreatorPanel::drawDeletePrompt(EditorContext& context, Result& result)
{
   if (!ImGui::BeginPopupModal(delete_popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
   {
      return;
   }
   const bool used = nodeedit::isUsed(context.document.scene(), _draft.id);
   if (used)
   {
      ImGui::Text("The open scene uses %s. Take it out of the scene first.", _source_name.c_str());
   }
   else
   {
      ImGui::Text("Delete %s?", _source_name.c_str());
      ImGui::TextDisabled("Other scene files that use it would miss it. This cannot be undone.");
   }
   ImGui::BeginDisabled(used);
   if (ImGui::Button("Delete"))
   {
      std::error_code error;
      if (std::filesystem::remove(_draft.origin, error))
      {
         context.log.add(LogWindow::Level::Info, "Deleted " + _draft.origin);
         result.removed_id = _draft.id;
         start(context, _draft.kind, (_draft.kind == NodeKind::Material) ? first_material : first_shape);
      }
      else
      {
         setStatus("Cannot delete " + _draft.origin + (error ? (": " + error.message()) : std::string()), true);
      }
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndDisabled();
   ImGui::SameLine();
   if (ImGui::Button("Keep it") || ImGui::IsKeyPressed(ImGuiKey_Escape))
   {
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
}

void CreatorPanel::handleKeys(EditorContext& context, Result& result)
{
   _focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
   if (!_focused)
   {
      return;
   }
   if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S) && saveProblem().empty() &&
       (hasUnsavedChanges() || !nodefile::isUserNode(_draft)))
   {
      result.saved = save(context);
   }
   if (ImGui::GetIO().WantTextInput || _code.isFocused())
   {
      return;  // text fields undo by themselves
   }
   if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z))
   {
      stepBack(_undo, _redo);
   }
   else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) || ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z))
   {
      stepBack(_redo, _undo);
   }
}

void CreatorPanel::updatePicture(EditorContext& context)
{
   if (!_pictures_ready)
   {
      _pictures_ready = true;
      std::string error;
      // drafts are not kept on disk: every change would leave a file
      if (!_shape_picture.initialize(error) || !_material_picture.initialize(error))
      {
         context.log.add(LogWindow::Level::Error, "Creator picture: " + error);
      }
   }
   const bool material = (_draft.kind == NodeKind::Material);
   if (_drawing.empty())
   {
      if (_text == _drawn)
      {
         if (std::exchange(_turn_changed, false))
         {
            if (material)
            {
               _material_picture.turn(picture_id, material_pixels, _turn.yaw, _turn.pitch, _turn.zoom);
            }
            else
            {
               _shape_picture.draw(_turn);
               _shape_tile.set(_shape_picture.picture());
            }
         }
         return;
      }
      _problem = nodefile::problem(_draft);
      if (!_problem.empty())
      {
         _drawn = _text;
         _messages.clear();
         return;
      }
      if (_code.isFocused() && (ImGui::GetTime() - _changed_at < typing_pause))
      {
         return;
      }
      std::string error;
      auto node = nodefile::copyOf(*nodefile::reread(_draft, error), picture_id);
      node.code = nodeedit::withLineMarks(node.code);
      _drawing = _text;
      _picture_library = context.library;
      _picture_library.add(std::move(node));
      if (!material)
      {
         _shape_picture.start(tilesubject::forNode(*_picture_library.find(picture_id), _picture_library), _picture_library);
      }
   }
   const auto& node = *_picture_library.find(picture_id);
   const bool draws_material = (node.kind == NodeKind::Material);
   std::optional<bool> drawn;
   if (!draws_material)
   {
      drawn = _shape_picture.poll(_picture_library);
   }
   else if (const auto texture = _material_picture.pollPreview(_picture_library, picture_id, material_pixels))
   {
      drawn = *texture != 0;
   }
   if (!drawn)
   {
      return;
   }
   if (!draws_material && *drawn)
   {
      _shape_tile.set(_shape_picture.picture());
   }
   _drawn = std::exchange(_drawing, {});
   const auto& error = draws_material ? _material_picture.error() : _shape_picture.error();
   _messages = !*drawn ? nodeedit::compileMessages(error, picture_id) : std::vector<nodeedit::CompileMessage>();
   _picture_note.clear();
   if (!*drawn)
   {
      _picture_note =
         _messages.empty() ? "Nothing to show: with these values it is empty or endless." : "This is the last version without an error.";
   }
   _turn_changed = _turn_changed || (*drawn && (_turn != PreviewTurn()));
}

void CreatorPanel::drawPicture(float side)
{
   const bool material = (_draft.kind == NodeKind::Material);
   const ImVec2 min = ImGui::GetCursorScreenPos();
   const ImVec2 max{min.x + side, min.y + side};
   ImGui::InvisibleButton("##turn", {side, side});
   ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
   const auto before = _turn;
   const auto& io = ImGui::GetIO();
   if (ImGui::IsItemActive())
   {
      _turn.yaw -= turn_per_pixel * io.MouseDelta.x / theme::scale();
      _turn.pitch = std::clamp(_turn.pitch + turn_per_pixel * io.MouseDelta.y / theme::scale(), -2.5f, 1.5f);
   }
   if (ImGui::IsItemHovered())
   {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      _turn.zoom = std::clamp(_turn.zoom * std::pow(1.15f, io.MouseWheel), farthest_zoom, closest_zoom);
      if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
      {
         _turn = {};
      }
   }
   _turn_changed = _turn_changed || (_turn != before);
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float rounding = theme::px(widgets::tile_rounding);
   draw->AddRectFilled(min, max, theme::color(theme::colors().raised_background), rounding);
   if (!material)
   {
      _shape_tile.draw(draw, min, side);
   }
   else if (const unsigned int texture = _material_picture.texture(picture_id); texture != 0)
   {
      // the picture has its origin at the bottom left
      draw->AddImageRounded(textureId(texture), min, max, {0, 1}, {1, 0}, IM_COL32_WHITE, rounding);
   }
   ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + side);
   const bool waiting = (_drawn != _text);
   const bool failed = !_picture_note.empty() || !_problem.empty();
   ImGui::PushStyleColor(ImGuiCol_Text, (failed && !waiting) ? theme::colors().warning : theme::colors().text_dim);
   const char* note = waiting ? "Drawing..."
                              : (!_problem.empty() ? "This is the last version without an error."
                                                   : (failed ? _picture_note.c_str() : "Shown at its default values"));
   ImGui::TextWrapped("%s", note);
   ImGui::PopStyleColor();
   ImGui::TextDisabled("Drag to turn, wheel to zoom, double-click to go back");
   ImGui::PopTextWrapPos();
}

void CreatorPanel::open(EditorContext& context)
{
   const auto kind = std::exchange(context.creator_request, std::nullopt);
   if (std::exchange(context.focus_creator, false) || kind)
   {
      context.show_creator = true;
      _to_front = true;
   }
   if (!kind)
   {
      return;
   }
   const char* first = (*kind == NodeKind::Material) ? first_material : first_shape;
   if (_draft.id.empty())
   {
      start(context, *kind, first);
   }
   else if (_draft.kind != *kind)
   {
      requestStart(context, *kind, first);
   }
}

void CreatorPanel::drawContents(EditorContext& context, Result& result)
{
   const auto tabs = [&](float height)
   {
      if (!ImGui::BeginTabBar("##views"))
      {
         return;
      }
      if (ImGui::BeginTabItem(ICON_FA_SLIDERS "  Settings"))
      {
         ImGui::BeginChild("##settings", {0, height}, (height == 0.0f) ? ImGuiChildFlags_AutoResizeY : ImGuiChildFlags_None);
         drawForm(context);
         ImGui::EndChild();
         ImGui::EndTabItem();
      }
      const auto flags = std::exchange(_show_code, false) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
      const std::string title = std::string(_messages.empty() ? ICON_FA_CODE : ICON_FA_CIRCLE_EXCLAMATION) + "  Code###code_tab";
      if (ImGui::BeginTabItem(title.c_str(), nullptr, flags))
      {
         _code.draw(_draft, _messages, {0, (height == 0.0f) ? theme::px(code_height) : height});
         ImGui::EndTabItem();
      }
      ImGui::EndTabBar();
   };

   const float side = theme::px(picture_side);
   if (ImGui::GetContentRegionAvail().x < theme::px(side_by_side_width))
   {
      drawPicture(std::min(side, ImGui::GetContentRegionAvail().x));
      drawStart(context);
      tabs(0.0f);
      drawActions(context, result);
      return;
   }
   ImGui::BeginChild("##picture", {side, 0});
   drawPicture(side);
   ImGui::EndChild();
   ImGui::SameLine(0, 2.0f * ImGui::GetStyle().ItemSpacing.x);
   ImGui::BeginChild("##form", {0, 0});
   drawStart(context);
   // the buttons and what they say stay in sight below the scrolling part
   const float lines = 1.0f + static_cast<float>(std::min<std::size_t>(_messages.size(), 4));
   const float footer = ImGui::GetFrameHeightWithSpacing() * 1.2f + lines * ImGui::GetTextLineHeightWithSpacing();
   const float tab_bar = ImGui::GetFrameHeightWithSpacing();
   tabs(std::max(ImGui::GetContentRegionAvail().y - footer - tab_bar, theme::px(120.0f)));
   drawActions(context, result);
   ImGui::EndChild();
}

CreatorPanel::Result CreatorPanel::draw(EditorContext& context)
{
   Result result;
   open(context);
   _focused = false;
   if (!context.show_creator)
   {
      _drawing.clear();
      _drawn = _text;  // nothing to wait for; the picture is made again when the panel opens
      _picture_stale = true;
      return result;
   }
   if (_draft.id.empty())
   {
      start(context, NodeKind::Primitive, first_shape);
   }
   // a tab next to the viewport until the user moves it
   if (const ImGuiWindow* viewport = ImGui::FindWindowByName(panel_names::viewport); (viewport != nullptr) && (viewport->DockId != 0))
   {
      ImGui::SetNextWindowDockID(viewport->DockId, ImGuiCond_FirstUseEver);
   }
   if (_to_front)
   {
      ImGui::SetNextWindowFocus();
   }
   if (ImGui::Begin(panel_names::creator, &context.show_creator))
   {
      _to_front = false;  // docking takes a frame or two, so it is asked for until the tab shows
      _text = nodefile::write(_draft);
      if (std::exchange(_picture_stale, false))
      {
         _drawn.clear();
      }
      drawDiscardPrompt(context);
      handleKeys(context, result);
      drawContents(context, result);
      _text = nodefile::write(_draft);
      keepForUndo();
      updatePicture(context);
   }
   else
   {
      // a hidden tab must not keep the editor busy
      _drawing.clear();
      _picture_stale = _picture_stale || (_drawn != _text);
      _drawn = _text;
   }
   ImGui::End();
   return result;
}
