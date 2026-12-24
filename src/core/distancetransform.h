#ifndef DISTANCETRANSFORM_H
#define DISTANCETRANSFORM_H

#include <glm/vec3.hpp>
#include <vector>

/// \brief exact distances on a grid (Felzenszwalb and Huttenlocher's distance transform), in time linear in the
/// number of samples.
namespace distancetransform
{
/// \brief the value that marks a sample nothing is measured from.
float far();

/// \brief turns squared, 0 at the samples to measure from and far() elsewhere, into the squared distance in cells from
/// every sample to the nearest of them; far() everywhere when there is none. Values run x fastest, then y, then z.
void squaredDistances(std::vector<float>& squared, const glm::ivec3& size);
}  // namespace distancetransform

#endif  // DISTANCETRANSFORM_H
