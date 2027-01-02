#ifndef PARTPLACING_H
#define PARTPLACING_H

#include <glm/vec3.hpp>
#include <map>
#include <string>

#include "editor/editorcontext.h"

/// \brief where a ready-made part goes when it is clicked or dropped. Patterns and cutters (holes, recesses, seams) show only
/// on an object, so with one selected the user is asked whether they go on it or on a new sample; without one they come on a
/// sample. No object changes without being named first.
namespace partplacing
{
/// \brief returns true for parts that show nothing by themselves: patterns and cutters.
bool needsObject(const NodeType& part);

/// \brief adds the part a click asks for, lets a rope or chain be drawn, or starts the question where it goes.
/// \param values parameter values by name, e.g. the size searched for
void click(EditorContext& context, const NodeType& part, const std::map<std::string, float>& values);

/// \brief puts a pattern or cutter on the object it was dropped on; beside all objects, on a sample at that point.
void drop(EditorContext& context, const NodeType& part, int object_id, const glm::vec3& world_position);

/// \brief puts a copy of one of the user's own parts into the scene and selects it.
void placeOwn(EditorContext& context, const UserPart& part, const glm::vec3& position);

/// \brief draws the open question, if any; call once per frame.
void drawChoice(EditorContext& context);
}  // namespace partplacing

#endif  // PARTPLACING_H
