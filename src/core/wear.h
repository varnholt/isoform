#ifndef WEAR_H
#define WEAR_H

#include "core/nodelibrary.h"
#include "core/scene.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>

/// \brief one entry of Add wear: ready-made material layers that make a shape look used.
struct WearKind
{
   const char* id;           //!< name for the command line and agents
   const char* name;         //!< text shown in the editor
   const char* description;  //!< what it adds, one sentence
   bool is_set;              //!< several layers at once; it has no single pattern size
};

/// \brief what the caller sets itself; values left out follow the kind and the size of the shape.
struct WearOptions
{
   std::optional<float> amount;  //!< 0..1; a set makes all its layers stronger or weaker with it, 0.5 leaves them
   std::optional<float> size;    //!< of the pattern, mm; not for sets
   std::optional<float> unevenness;
   std::optional<float> seed;
};

namespace wear
{
/// \brief everything Add wear offers, single layers first.
std::span<const WearKind> kinds();

/// \brief the kind with this id, or null.
const WearKind* findKind(std::string_view id);

/// \brief puts the kind's layers on top of the shape's material. They are normal layers: nothing marks them as wear.
/// A shape without material gets the default grey as its bottom layer first.
/// \param shape_size the shape's longest side in mm, which the patterns are sized by
/// \return the index of the first new layer
std::size_t add(SceneObject& object, const WearKind& kind, float shape_size, const WearOptions& options, const NodeLibrary& library);
}  // namespace wear

#endif
