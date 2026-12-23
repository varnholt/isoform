#ifndef SHADOWBOX_H
#define SHADOWBOX_H

#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <vector>

#include "core/nodelibrary.h"
#include "core/scene.h"

/// \brief ShadowBox, as in ZBrush: a shape built from its front, side and top silhouettes.
///
/// It is a plain group of three Outline shapes, each extruded straight through the model and intersected with the
/// others, so what is left is the shape whose shadows on the three walls are the silhouettes. Each silhouette stays
/// an ordinary Outline, edited with Edit points in its own view (Front, Left, Top).
namespace shadowbox
{
/// \brief the three silhouettes, as world coordinates seen from the matching view; each point is (a, b, rounding)
/// like an Outline point (rounding -1 smooth, 0 a sharp corner, r > 0 a rounded corner).
struct Silhouettes
{
   std::vector<glm::vec3> front;  //!< (x, z): the shadow on the back wall, as the Front view shows it
   std::vector<glm::vec3> side;   //!< (y, z): the shadow on the side wall; the Left view shows +Y to the left
   std::vector<glm::vec3> top;    //!< (x, y): the shadow on the floor, as the Top view shows it
};

enum class View
{
   Front,
   Side,
   Top,
};

/// \brief the silhouettes a new ShadowBox starts with: a rounded dome about 40 mm wide.
Silhouettes defaultSilhouettes();

/// \brief creates the ShadowBox group with its three silhouettes, depths already fitted; it is not in the tree yet.
/// \return nothing and an error when a silhouette has fewer than 3 or more than 32 points or the library lacks a node
std::optional<SceneObject> make(Scene& scene, const NodeLibrary& library, const Silhouettes& silhouettes, std::string& error);

/// \brief returns true when the object is a group made like make() does: three extruded Outlines, front, side and top.
bool isShadowBox(const SceneObject& object);

/// \brief returns the silhouette shape of a ShadowBox for one view, or nullptr when the object is not a ShadowBox.
SceneObject* silhouette(SceneObject& object, View view);

/// \brief sets each silhouette's extrusion so it reaches just past the other two, after silhouettes were edited.
void fitDepths(SceneObject& object, const NodeLibrary& library);
}  // namespace shadowbox

#endif  // SHADOWBOX_H
