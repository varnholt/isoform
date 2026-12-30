#pragma once
#include <cstdint>

#include "core/seamnetwork.h"
#include "core/seamproto.h"

/// \brief a laid-out case as plain triangles, the way a real model arrives.
inline seamproto::PartSurface trianglesOf(const seamproto::Layout& layout)
{
   seamproto::PartSurface surface;
   surface.positions = layout.mesh.positions;
   for (std::size_t f = 0; f < layout.mesh.faces.size(); ++f)
   {
      const auto& c = layout.mesh.faces[f].corners;
      surface.triangles.push_back({c[0], c[1], c[2]});
      surface.triangles.push_back({c[0], c[2], c[3]});
      surface.triangleParts.insert(surface.triangleParts.end(), 2, layout.facePart[f]);
   }
   return surface;
}

inline constexpr float testCreaseAngle = 0.7f;  //!< 40 degrees
