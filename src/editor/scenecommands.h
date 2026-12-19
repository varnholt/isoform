#ifndef SCENECOMMANDS_H
#define SCENECOMMANDS_H

#include <filesystem>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <string>

#include "core/nodelibrary.h"
#include "core/scene.h"
#include "editor/document.h"
#include "gpu/volumesampler.h"

/// \brief scene edits shared by the panels and the keyboard. Each one changes the document and touches it.
namespace scenecommands
{
/// \brief returns the boolean mode of an object's operation; unknown operations count as Add.
BooleanMode operationMode(const SceneObject& object, const NodeLibrary& library);

/// \brief returns true when the object is the first visible child of its group, which the others combine with.
bool isBase(const Scene& scene, int id);

/// \brief switches an object's operation to another mode, keeping the blend style and its values where possible.
void setOperationMode(SceneObject& object, const NodeLibrary& library, BooleanMode mode);

/// \brief switches an object's operation to another blend style of the same mode, keeping values with the same name.
void setOperation(SceneObject& object, const NodeLibrary& library, const NodeType& operation);

/// \brief returns the mode after this one: Add, Subtract, Intersect, Add, ...
BooleanMode nextMode(BooleanMode mode);

/// \brief returns the object's position among its siblings, or -1.
int indexInParent(const Scene& scene, int id);

/// \brief returns the group holding the object, or nullptr for the root and unknown ids.
const SceneObject* parentOf(const Scene& scene, int id);

/// \brief returns the matrix from the object's parent space to world space.
glm::mat4 parentWorldMatrix(const Scene& scene, int id);

/// \brief changes the object's transform so its world matrix becomes the given one.
void setWorldMatrix(Scene& scene, int id, const glm::mat4& world);

/// \brief splits a matrix into position, rotation (X, then Y, then Z, in degrees) and scale.
Transform decompose(const glm::mat4& matrix);

/// \brief creates a primitive at a world position. It goes after the selected shape in its group, into a
/// selected group, or at the end of the scene, and becomes the selection.
/// \return the new object id, or 0 when the library has no matching operation
int createShape(
   Document& document,
   const NodeLibrary& library,
   const NodeType& primitive,
   BooleanMode mode,
   const glm::vec3& world_position
);

/// \brief adds a textured image plane behind the current focus point for use as a modelling reference.
/// \return the new object id, or 0 with an error when the image or required nodes are unavailable
int createReferenceImage(
   Document& document,
   const NodeLibrary& library,
   const std::filesystem::path& image_path,
   const glm::vec3& focus,
   std::string& error
);

/// \brief creates an empty group at the same place a shape would go and selects it.
int createGroup(Document& document, const NodeLibrary& library);

/// \brief wraps the selected siblings of the primary selection into a new group.
void groupSelection(Document& document, const NodeLibrary& library);

/// \brief replaces the selected groups by their children, keeping where everything is in the world.
void ungroupSelection(Document& document);

/// \brief copies the selected objects next to the originals and selects the copies.
void duplicateSelection(Document& document);

/// \brief removes the selected objects.
void deleteSelection(Document& document);

/// \brief returns a generous box around the visible origins and outline points, as the search area for finding the real bounds.
Bounds searchBox(const Scene& scene);

/// \brief returns a copy of the scene in which only one object (with its children) is visible.
Scene isolate(const Scene& scene, int id);

/// \brief returns the top-level selected objects: a selected child of a selected group is left out.
std::vector<int> topLevelSelection(const Document& document);

/// \brief moves an object to a group and index, keeping its place in the world.
/// \param index position among the target's children before the object is taken out
bool moveObject(Document& document, int id, int parent_id, int index);

/// \brief gives a shape, or every shape inside a group, a material.
///
/// Normally the material replaces the base layer's look and the layers above stay, so wear and dirt survive a
/// change of the base. With on_edges it goes on top as a new layer masked to the edges instead; a shape without
/// layers gets it as its base either way.
/// \return false when the id is unknown
bool applyMaterial(Document& document, const NodeLibrary& library, int id, const NodeType& material, bool on_edges);

/// \brief assigns an image to the built-in image material and validates the source asset.
bool applyImageMaterial(
   Document& document,
   const NodeLibrary& library,
   int id,
   const std::filesystem::path& image_path,
   bool on_edges,
   std::string& error
);
}  // namespace scenecommands

#endif  // SCENECOMMANDS_H
