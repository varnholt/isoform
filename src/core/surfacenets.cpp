#include "core/surfacenets.h"
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>

namespace
{
// One dual vertex can only represent a single patch. Both signs must
// connect along cube edges and each square can have at most two crossings.
bool singlePatch(unsigned mask)
{
   for (unsigned axis : {1u, 2u, 4u})
   {
      unsigned a = axis == 1 ? 2 : 1, b = 7 ^ axis ^ a;
      for (unsigned f : {0u, axis})
      {
         auto inside = [&](unsigned i) { return (mask >> (f + i)) & 1u; };
         if (inside(0) == inside(a + b) && inside(a) == inside(b) && inside(a) != inside(0))
         {
            return false;
         }
      }
   }
   for (unsigned bits : {mask, 255u - mask})
   {
      if (!bits)
      {
         continue;
      }
      unsigned seen = bits & (~bits + 1u);
      for (unsigned prev = 0; prev != seen;)
      {
         prev = seen;
         for (unsigned i = 0; i < 8; i++)
         {
            if (seen & (1u << i))
            {
               for (unsigned axis : {1u, 2u, 4u})
               {
                  seen |= bits & (1u << (i ^ axis));
               }
            }
         }
      }
      if (seen != bits)
      {
         return false;
      }
   }
   return true;
}
}  // namespace

std::expected<PolygonMesh, std::string> surfaceNets(DistanceGrid g, size_t* adjusted)
{
   size_t count = 1;
   for (int axis = 0; axis < 3; ++axis)
   {
      if (g.size[axis] < 3 || count > g.values.size() / g.size[axis] || !std::isfinite(g.origin[axis]))
      {
         return std::unexpected("Invalid grid dimensions");
      }
      count *= g.size[axis];
   }
   if (count != g.values.size() || !(g.cell_size > 0) || !std::isfinite(g.cell_size))
   {
      return std::unexpected("Invalid grid");
   }
   const size_t width = g.size.x, plane = width * g.size.y;

   const size_t stride[] = {1, width, plane};
   const size_t corners[] = {0, 1, width, width + 1, plane, plane + 1, plane + width, plane + width + 1};
   bool valid[256];
   for (unsigned i = 0; i < 256; i++)
   {
      valid[i] = singlePatch(i);
   }
   // Resolve ambiguous cells by removing the shallowest interior sample.
   // Only solid-to-empty edits are allowed, so neighbours cannot oscillate.
   size_t edits = 0;
   for (int pass = 0;; pass++)
   {
      const auto before = edits;
      for (int z = 0; z < g.size.z - 1; z++)
      {
         for (int y = 0; y < g.size.y - 1; y++)
         {
            for (int x = 0; x < g.size.x - 1; x++)
            {
               auto* d = g.values.data() + x + y * width + z * plane;
               unsigned mask = 0;
               for (unsigned i = 0; i < 8; i++)
               {
                  if (d[corners[i]] < 0)
                  {
                     mask |= 1u << i;
                  }
               }
               if (valid[mask])
               {
                  continue;
               }
               if (pass == 12)
               {
                  return std::unexpected("Ambiguous cells remain; decrease grid spacing");
               }
               float* closest = nullptr;
               for (auto j : corners)
               {
                  if (d[j] < 0 && (!closest || d[j] > *closest))
                  {
                     closest = d + j;
                  }
               }
               if (!closest || *closest < -g.cell_size)
               {
                  return std::unexpected("Unresolved surface crossing");
               }
               *closest = -*closest;
               edits++;
            }
         }
      }
      if (edits == before)
      {
         break;
      }
   }
   if (adjusted)
   {
      *adjusted = edits;
   }
   constexpr uint32_t missing = UINT32_MAX;
   std::vector<uint32_t> ids(2 * plane, missing);
   PolygonMesh mesh;
   for (int z = 0; z < g.size.z; z++)
   {
      for (int y = 0; y < g.size.y; y++)
      {
         for (int x = 0; x < g.size.x; x++)
         {
            const size_t index = x + y * width + z * plane;
            const float first = g.values[index];
            const bool last = x + 1 == g.size.x || y + 1 == g.size.y || z + 1 == g.size.z;
            if (!std::isfinite(first))
            {
               return std::unexpected("Non-finite grid sample");
            }
            if ((!x || !y || !z || last) && first <= 0)
            {
               return std::unexpected("Surface touches grid boundary");
            }
            if (last)
            {
               continue;
            }
            const size_t slot = index % ids.size();
            ids[slot] = missing;
            float d[8];
            unsigned mask = 0;
            for (int i = 0; i < 8; i++)
            {
               d[i] = g.values[index + (i & 1) + ((i >> 1) & 1) * width + (i >> 2) * plane];
               if (d[i] < 0)
               {
                  mask |= 1u << i;
               }
            }
            if (mask == 0 || mask == 255)
            {
               continue;
            }
            glm::vec3 sum(0);
            int hits = 0;
            for (int i = 0; i < 8; i++)
            {
               for (int axis = 0; axis < 3; axis++)
               {
                  int j = i | (1 << axis);
                  if ((d[i] < 0) == (d[j] < 0))
                  {
                     continue;
                  }
                  glm::vec3 q(i & 1, (i >> 1) & 1, i >> 2);
                  q[axis] = d[i] / (d[i] - d[j]);
                  sum += q;
                  hits++;
               }
            }
            ids[slot] = static_cast<uint32_t>(mesh.positions.size());
            mesh.positions.push_back(g.origin + g.cell_size * (glm::vec3(x, y, z) + glm::clamp(sum / float(hits), 0.001f, 0.999f)));
            // The three other incident cells precede this cell in scan order.
            for (int axis = 0; axis < 3; axis++)
            {
               if ((first < 0) == (d[size_t{1} << axis] < 0))
               {
                  continue;
               }
               const size_t a = stride[(axis + 1) % 3], b = stride[(axis + 2) % 3];
               if (index < a + b)
               {
                  return std::unexpected("Missing grid padding");
               }
               PolygonFace face{{ids[slot], ids[(index - a) % ids.size()], ids[(index - a - b) % ids.size()], ids[(index - b) % ids.size()]}
               };
               if (std::ranges::find(face.corners, missing) != face.corners.end())
               {
                  return std::unexpected("Missing surface neighbour");
               }
               if (first >= 0)
               {
                  std::swap(face.corners[1], face.corners[3]);
               }
               mesh.faces.push_back(face);
            }
         }
      }
   }
   if (mesh.faces.empty())
   {
      return std::unexpected("No sampled surface");
   }
   return mesh;
}
