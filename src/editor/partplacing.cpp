#include "editor/partplacing.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <optional>
#include <utility>
#include <vector>

#include "core/linepart.h"
#include "core/partobject.h"
#include "core/shadergenerator.h"
#include "editor/linetool.h"
#include "editor/modelingtools.h"
#include "editor/scenecommands.h"
#include "editor/theme.h"
#include "editor/valuecard.h"
#include "gpu/groundprobe.h"

namespace
{
constexpr const char* choice_popup = "##part_choice";
constexpr float choice_width = 300.0f;  // unscaled pixels; the reason wraps at it

bool cuts(const SceneObject& object, const NodeLibrary& library)
{
   return scenecommands::operationMode(object, library) == BooleanMode::Subtract;
}

/// \brief the object a part can go on: the selected one, or what it cuts when it is a cutter itself, so the next hole goes into
/// the same object as the last. 0 for none.
int targetOf(const EditorContext& context)
{
   const Scene& scene = context.document.scene();
   const SceneObject* selected = scene.find(context.document.primary());
   if ((selected == nullptr) || (selected->id == scene.root().id) || (selected->kind == SceneObject::Kind::Light))
   {
      return 0;
   }
   if (const SceneObject* parent = scenecommands::parentOf(scene, selected->id); parent != nullptr)
   {
      for (int at = scenecommands::indexInParent(scene, selected->id); at >= 0; --at)
      {
         const SceneObject& sibling = parent->children[static_cast<std::size_t>(at)];
         if (!cuts(sibling, context.library) && hasVisibleGeometry(sibling))
         {
            return sibling.id;
         }
      }
   }
   return 0;
}

/// \brief where a clicked cutter starts: on top of the object, in the middle or beside it when the middle is open or taken.
glm::vec3 placeOnTop(const EditorContext& context, int target_id)
{
   const Scene& scene = context.document.scene();
   const auto box = (context.scene_bounds != nullptr) ? context.scene_bounds->boundsOf(target_id) : std::nullopt;
   if (!box)
   {
      return context.focus_point();
   }
   constexpr float beside_share = 0.3f;
   constexpr float taken_share = 0.15f;
   constexpr float clearance = 1.0f;  // mm: how far above the object the rays start
   const glm::vec3 size = box->max - box->min;
   // measured boxes are a little larger than the object; half millimetres give back the middle of most
   const auto tidy = [](const glm::vec2& at) { return 0.5f * glm::round(2.0f * at); };
   const glm::vec3 middle = 0.5f * (box->min + box->max);
   std::vector<Ray> rays;
   for (const glm::vec2& side : std::array<glm::vec2, 9>{{{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}}})
   {
      const glm::vec2 at = tidy(glm::vec2(middle) + beside_share * side * glm::vec2(size));
      rays.push_back({{at, box->max.z + clearance}});
   }
   const glm::vec3 fallback{middle.x, middle.y, box->max.z};
   std::vector<std::optional<float>> distances;
   std::string error;
   GroundProbe probe(generateObjectCode(scene, context.library, target_id), scene.find(target_id)->name);
   if (!probe.cast(rays, distances, error))
   {
      context.log.add(LogWindow::Level::Info, error);
      return fallback;
   }
   std::vector<glm::vec2> taken;
   for (const SceneObject& sibling : scenecommands::parentOf(scene, target_id)->children)
   {
      if (cuts(sibling, context.library))
      {
         taken.emplace_back(scene.worldMatrix(sibling.id)[3]);
      }
   }
   const float apart = taken_share * std::min(size.x, size.y);
   std::optional<glm::vec3> first;
   for (std::size_t i = 0; i < rays.size(); ++i)
   {
      if (!distances[i])
      {
         continue;
      }
      const glm::vec3 point = rays[i].origin + *distances[i] * rays[i].direction;
      first = first.value_or(point);
      if (std::ranges::none_of(taken, [&](const glm::vec2& other) { return glm::distance(other, glm::vec2(point)) < apart; }))
      {
         return point;
      }
   }
   return first.value_or(fallback);
}

void applyPattern(EditorContext& context, const NodeType& pattern, int object_id)
{
   if (SceneObject* object = context.document.scene().find(object_id);
       (object != nullptr) && applyRelief(*object, pattern, context.library))
   {
      context.document.select(object_id);
      context.document.touch();
      valuecard::openForSelection(context);
   }
}

void cut(
   EditorContext& context,
   const NodeType& cutter,
   int object_id,
   const glm::vec3& position,
   const std::map<std::string, float>& values
)
{
   // right after the object, as a cutter takes away from what is above it; inside a group from all of it
   context.document.select(object_id);
   context.create_values = values;
   modelingtools::createObject(context, cutter, BooleanMode::Subtract, position);
   valuecard::openForSelection(context);
}

/// \brief adds a sample that carries the part.
/// \param position where it stands; without one at the focus point, or on the floor beside the model
void addSample(
   EditorContext& context,
   const NodeType& part,
   const std::map<std::string, float>& values,
   const std::optional<glm::vec3>& position
)
{
   Scene& scene = context.document.scene();
   const bool pattern = part.kind == NodeKind::Pattern;
   auto sample = pattern ? reliefSample(scene, part, context.library) : cutterSample(scene, part, context.library, values);
   const SceneObject& body = pattern ? sample : sample.children.front();
   const NodeType& body_type = *context.library.find(body.shape.type_id);
   const auto size = [&](const char* name)
   {
      const int index = body_type.parameterIndex(name);
      return (index >= 0) ? body.shape.values[static_cast<std::size_t>(index)].x : 0.0f;
   };
   const float half_width = std::max(0.5f * size("width"), size("radius"));
   const auto model = (context.scene_bounds != nullptr) ? context.scene_bounds->sceneBounds() : std::nullopt;
   if (position)
   {
      sample.transform.position = *position;
   }
   else if (model && hasVisibleGeometry(scene.root()))
   {
      constexpr float gap = 10.0f;
      sample.transform.position = {std::round(model->max.x + gap + half_width), std::round(0.5f * (model->min.y + model->max.y)), 0.0f};
   }
   else
   {
      sample.transform.position = context.focus_point();
   }
   // the cutter is selected, so that its sizes are what the Properties panel shows
   const int shown = pattern ? 0 : sample.children.back().id;
   const int id = scene.insert(std::move(sample), scene.root().id, static_cast<int>(scene.root().children.size()));
   context.document.select((shown != 0) ? shown : id);
   context.document.touch();
   valuecard::openForSelection(context);
   if (!position)
   {
      context.commands.post(Command::ZoomExtents);  // it may stand outside the view, or be larger
   }
}
}  // namespace

bool partplacing::needsObject(const NodeType& part)
{
   return part.cutter || (part.kind == NodeKind::Pattern);
}

void partplacing::click(EditorContext& context, const NodeType& part, const std::map<std::string, float>& values)
{
   if (linepart::isLine(part))
   {
      linetool::start(context, part);
   }
   else if (!needsObject(part))
   {
      context.create_values = values;
      modelingtools::createObject(context, part, BooleanMode::Union, context.focus_point());
      valuecard::openForSelection(context);
   }
   else if (const int target = targetOf(context); target != 0)
   {
      context.part_choice = PartChoice{.type_id = part.id, .values = values, .target_id = target};
   }
   else
   {
      addSample(context, part, values, std::nullopt);
   }
}

void partplacing::drop(EditorContext& context, const NodeType& part, int object_id, const glm::vec3& world_position)
{
   const auto values = std::exchange(context.create_values, {});
   const SceneObject* object = (object_id != 0) ? context.document.scene().find(object_id) : nullptr;
   if (object == nullptr)
   {
      addSample(context, part, values, world_position);
   }
   else if (part.cutter)
   {
      cut(context, part, object_id, world_position, values);
   }
   else if (reliefProblem(*object).empty())
   {
      applyPattern(context, part, object_id);
   }
   else
   {
      context.part_choice = PartChoice{.type_id = part.id, .values = values, .target_id = object_id};
   }
}

void partplacing::placeOwn(EditorContext& context, const UserPart& part, const glm::vec3& position)
{
   const bool first = !hasVisibleGeometry(context.document.scene().root());
   context.document.select(userparts::place(context.document.scene(), part, position));
   context.document.touch();
   if (first)
   {
      context.commands.post(Command::ZoomExtents);  // it may be far larger than what the empty view shows
   }
}

void partplacing::drawChoice(EditorContext& context)
{
   if (!context.part_choice)
   {
      return;
   }
   if (!context.part_choice->opened)
   {
      ImGui::OpenPopup(choice_popup);
      context.part_choice->opened = true;
   }
   const SceneObject* target = context.document.scene().find(context.part_choice->target_id);
   const NodeType* part = context.library.find(context.part_choice->type_id);
   if (!ImGui::BeginPopup(choice_popup))
   {
      context.part_choice.reset();
      return;
   }
   if ((target == nullptr) || (part == nullptr))
   {
      ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
      return;
   }
   const std::string problem = part->cutter ? std::string() : reliefProblem(*target);
   const std::string on_target = (part->cutter ? "Cut it into " : "Put it on ") + target->name;
   const ImVec2 button{theme::px(choice_width), 0.0f};
   ImGui::TextColored(theme::colors().text_dim, "%s", part->name.c_str());
   ImGui::BeginDisabled(!problem.empty());
   const bool use_target = ImGui::Button((on_target + "###target").c_str(), button);
   ImGui::EndDisabled();
   if (!problem.empty())
   {
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + button.x);
      ImGui::TextColored(theme::colors().text_dim, "%s", problem.c_str());
      ImGui::PopTextWrapPos();
   }
   const bool use_sample = ImGui::Button(part->cutter ? "Add a new plate with it" : "Add a new sample with it", button);
   if (use_target || use_sample)
   {
      const auto choice = *context.part_choice;
      if (use_sample)
      {
         addSample(context, *part, choice.values, std::nullopt);
      }
      else if (part->cutter)
      {
         cut(context, *part, choice.target_id, placeOnTop(context, choice.target_id), choice.values);
      }
      else
      {
         applyPattern(context, *part, choice.target_id);
      }
      ImGui::CloseCurrentPopup();
   }
   ImGui::EndPopup();
}
