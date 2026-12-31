#ifndef GROUNDPROBE_H
#define GROUNDPROBE_H

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/bounds.h"
#include "core/nodelibrary.h"
#include "core/scene.h"
#include "core/shadergenerator.h"
#include "gpu/raycaster.h"

/// \brief casts rays at a ground of any size. A scene that is too much for one shader program is measured in several
/// smaller ones, each with some of its objects. Needs a current OpenGL context with loaded functions.
class GroundProbe
{
public:
   /// \brief a ground of one object.
   /// \param object the code of one object, always measured as a whole
   GroundProbe(GeneratedScene object, std::string name);

   /// \brief a ground of many objects.
   /// \param scene everything visible in it is ground
   /// \param library outlives the probe
   /// \param boxes measured boxes of the scene's objects, which make this faster
   GroundProbe(Scene scene, const NodeLibrary& library, const ObjectBoundsMap& boxes);

   /// \brief the distance to the ground along each ray; nothing where it is missed.
   bool cast(const std::vector<Ray>& rays, std::vector<std::optional<float>>& distances, std::string& error);

private:
   struct Piece
   {
      std::vector<int> additions;  //!< the objects in it, see scenepieces::separateAdditions; empty for a single object
      GeneratedScene code;
      std::unique_ptr<RayCaster> caster;
   };

   Piece pieceOf(std::vector<int> additions) const;
   bool divide(std::size_t index);

   Scene _scene;
   const NodeLibrary* _library = nullptr;
   ObjectBoundsMap _boxes;
   std::string _name;
   std::vector<Piece> _pieces;
};

/// \brief what to tell the user when the graphics driver refuses the program of one object.
std::string tooDetailedToMeasure(const std::string& name);

#endif  // GROUNDPROBE_H
