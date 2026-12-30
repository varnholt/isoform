#include "gpu/groundprobe.h"

#include <algorithm>
#include <iterator>
#include <utility>

#include "core/scenepieces.h"

GroundProbe::GroundProbe(GeneratedScene object, std::string name) : _name(std::move(name))
{
   _pieces.push_back({{}, std::move(object), std::make_unique<RayCaster>()});
}

GroundProbe::GroundProbe(Scene scene, const NodeLibrary& library, const ObjectBoundsMap& boxes)
    : _scene(std::move(scene)), _library(&library), _boxes(boxes)
{
   auto additions = scenepieces::separateAdditions(_scene, library);
   if (!additions.empty())
   {
      _pieces.push_back(pieceOf(std::move(additions)));
   }
}

GroundProbe::Piece GroundProbe::pieceOf(std::vector<int> additions) const
{
   Scene scene = _scene;
   scenepieces::keepOnly(scene, *_library, additions);
   return {std::move(additions), generateSceneCode(scene, *_library, ParameterBinding::Live, &_boxes), std::make_unique<RayCaster>()};
}

/// \brief puts two pieces with half the objects each in the place of one; false when it holds a single object.
bool GroundProbe::divide(std::size_t index)
{
   const std::vector<int> additions = _pieces[index].additions;
   if (additions.size() < 2)
   {
      return false;
   }
   const auto middle = additions.begin() + static_cast<std::ptrdiff_t>(additions.size() / 2);
   _pieces[index] = pieceOf({additions.begin(), middle});
   _pieces.insert(_pieces.begin() + static_cast<std::ptrdiff_t>(index) + 1, pieceOf({middle, additions.end()}));
   return true;
}

bool GroundProbe::cast(const std::vector<Ray>& rays, std::vector<std::optional<float>>& distances, std::string& error)
{
   distances.assign(rays.size(), std::nullopt);
   for (std::size_t i = 0; i < _pieces.size();)
   {
      std::vector<std::optional<float>> found;
      if (!_pieces[i].caster->cast(_pieces[i].code, rays, found, error))
      {
         if (divide(i))
         {
            continue;
         }
         const SceneObject* object = _pieces[i].additions.empty() ? nullptr : _scene.find(_pieces[i].additions.front());
         error = tooDetailedToMeasure((object != nullptr) ? object->name : _name);
         return false;
      }
      for (std::size_t ray = 0; ray < rays.size(); ++ray)
      {
         if (found[ray] && (!distances[ray] || (*found[ray] < *distances[ray])))
         {
            distances[ray] = found[ray];
         }
      }
      ++i;
   }
   error.clear();
   return true;
}

std::string tooDetailedToMeasure(const std::string& name)
{
   return "\"" + name +
          "\" has too much detail for the graphics driver to measure in one go. Switch off some of its modifiers, such as "
          "cracks, pits or surface noise, or hide it, then try again and switch them back on afterwards.";
}
