#ifndef SKELETONEDITING_H
#define SKELETONEDITING_H

#include <vector>

#include "core/scene.h"

class EditorExtensions;
struct EditorContext;
struct ParameterSpec;

/// \brief editing the balls of a Skeleton shape, Isoform's answer to ZBrush's ZSpheres: grow, move and size balls
/// in the viewport, or type exact values in the Properties panel.
namespace skeletonediting
{
/// \brief id of the viewport tool that shows the balls and links over the model.
constexpr const char* edit_balls_tool_id = "edit_balls";

/// \brief returns the object's editable ball list (its shape has a balls parameter), or nullptr.
std::vector<SkeletonBall>* ballsOf(SceneObject* object, const NodeLibrary& library);

/// \brief draws the ball list of the Properties panel: the tool button, the mode, symmetry, a row per ball with its
/// exact position and radius, and Add child and Delete. Returns true when the balls changed.
bool drawList(EditorContext& context, const ParameterSpec& spec, std::vector<SkeletonBall>& balls);

/// \brief adds the Edit balls viewport tool.
void addEditBallsTool(EditorExtensions& extensions);
}  // namespace skeletonediting

#endif  // SKELETONEDITING_H
