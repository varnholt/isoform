#ifndef RAYCASTER_H
#define RAYCASTER_H

#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <vector>

#include "core/shadergenerator.h"

/// \brief a straight line to follow through a scene, millimetres.
struct Ray
{
   glm::vec3 origin{0.0f};
   glm::vec3 direction{0.0f, 0.0f, -1.0f};  //!< unit length
};

/// \brief finds on the GPU where rays first meet a scene's surface. Needs a current OpenGL context with loaded
/// functions.
class RayCaster
{
public:
   RayCaster();
   ~RayCaster();
   RayCaster(const RayCaster&) = delete;
   RayCaster& operator=(const RayCaster&) = delete;

   /// \brief fills \p distances with how far along each ray the surface is, nothing where the ray meets none. A ray that
   /// starts inside something goes back until it is outside, so its distance is negative. Scenes that differ only in
   /// values share one program.
   bool cast(const GeneratedScene& scene, const std::vector<Ray>& rays, std::vector<std::optional<float>>& distances, std::string& error);

private:
   struct Impl;
   Impl* _impl = nullptr;
};

#endif  // RAYCASTER_H
