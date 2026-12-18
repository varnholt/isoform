#ifndef SCENEBOUNDS_H
#define SCENEBOUNDS_H

#include <optional>

#include "core/bounds.h"
#include "core/scene.h"
#include "gpu/volumesampler.h"

/// \brief keeps a measured world-space box for every object of the scene, so rendering can skip far-away objects
/// and zoom-to-everything, STL export and drag creation know real sizes.
///
/// Boxes are measured on the GPU from each object's own code (generateObjectCode). An object whose code or values
/// changed since its last measurement has no box until it is measured again, so a stale box never clips it.
class SceneBounds
{
public:
   /// \brief measures the objects that changed. Cheap when nothing changed; call once per frame.
   /// \param time_budget_ms stops measuring after this long and continues next frame
   void update(const Scene& scene, const NodeLibrary& library, VolumeSampler& sampler, float time_budget_ms);

   /// \brief returns the boxes of all objects that have an up-to-date measurement, plus those of groups that could
   /// not be measured as a whole but whose added members all could.
   const ObjectBoundsMap& objectBounds() const;

   /// \brief returns the box of one object, if measured.
   std::optional<Bounds> boundsOf(int id) const;

   /// \brief returns the box around all visible objects, once every visible object is measured. When the scene as a
   /// whole cannot be measured, it is built from its members' boxes, where cutting members never make it bigger.
   std::optional<Bounds> sceneBounds() const;

   /// \brief returns true when every visible object has been measured since its last change.
   bool isComplete() const;

   /// \brief forgets every measurement, e.g. after loading another scene.
   void clear();

private:
   struct Entry;
   ObjectBoundsMap _bounds;  //!< measured boxes
   ObjectBoundsMap _all;     //!< measured boxes plus those of groups built from their members' boxes
   std::unordered_map<int, std::size_t> _signatures;  //!< hash of an object's code and values when it was measured
   std::optional<Bounds> _scene_bounds;
   bool _complete = false;
};

#endif  // SCENEBOUNDS_H
