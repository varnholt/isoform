#include "core/primitivemesh.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/glm.hpp>
#include <map>
#include <numbers>
#include "core/revolvemesh.h"

namespace
{
using Id = uint32_t;
using Ring = std::vector<Id>;
using V3 = glm::vec3;
using Result = std::expected<PolygonMesh, std::string>;
constexpr float pi = std::numbers::pi_v<float>;
constexpr float tau = 2 * pi;

V3 direction(float angle)
{
   return {std::cos(angle), std::sin(angle), 0};
}

/// \brief the unit vector a fraction `t` of the way along the great circle from unit `from` to unit `to`.
V3 slerp(V3 from, V3 to, float t)
{
   const float angle = std::acos(std::clamp(glm::dot(from, to), -1.f, 1.f));
   if (angle < 1e-6f)
   {
      return from;
   }
   return (std::sin((1 - t) * angle) * from + std::sin(t * angle) * to) / std::sin(angle);
}

struct Builder
{
   PolygonMesh mesh;

   Id point(V3 p)
   {
      mesh.positions.push_back(p);
      return static_cast<Id>(mesh.positions.size() - 1);
   }

   void quad(Id a, Id b, Id c, Id d)
   {
      mesh.faces.push_back({{a, b, c, d}});
   }

   /// \brief a ring of points `radius` from `centre` in the plane of `across` and `up`, the first towards the
   /// (-across, -up) corner, so a square grid laid into the ring meets it with a corner there.
   Ring ring(V3 centre, V3 across, V3 up, float radius, int count)
   {
      Ring ids;
      for (int i = 0; i < count; ++i)
      {
         const float a = tau * static_cast<float>(i) / static_cast<float>(count) - 0.75f * pi;
         ids.push_back(point(centre + radius * (std::cos(a) * across + std::sin(a) * up)));
      }
      return ids;
   }

   Ring circle(float radius, float z, int count)
   {
      return ring({0, 0, z}, {1, 0, 0}, {0, 1, 0}, radius, count);
   }

   /// \brief one row of quads between two closed rings of the same length.
   void bridge(const Ring& a, const Ring& b)
   {
      for (size_t i = 0; i < a.size(); ++i)
      {
         const size_t j = (i + 1) % a.size();
         quad(a[i], a[j], b[j], b[i]);
      }
   }

   bool hasEdge(Id from, Id to) const
   {
      return std::ranges::any_of(
         mesh.faces,
         [&](const PolygonFace& f)
         {
            for (int k = 0; k < 4; ++k)
            {
               if ((f.corners[k] == from) && (f.corners[(k + 1) % 4] == to))
               {
                  return true;
               }
            }
            return false;
         }
      );
   }

   /// \brief closes a ring of 4n points with an n by n grid of quads, as an artist closes a round end without a pole.
   /// `inside(t, edge)` places a grid point: `t` runs from 0 in the middle to 1 on the ring, `edge` is the point of the
   /// ring the grid line through it heads for. The grid turns to face away from what the ring already joins.
   void disc(const Ring& rim, const std::function<V3(float, V3)>& inside)
   {
      const int n = static_cast<int>(rim.size()) / 4;
      const bool flip = hasEdge(rim[0], rim[1]);
      const auto edge = [&](float s)
      {
         const int k = static_cast<int>(std::floor(s));
         const auto& p = mesh.positions;
         return glm::mix(p[rim[k % rim.size()]], p[rim[(k + 1) % rim.size()]], s - static_cast<float>(k));
      };
      std::vector<Id> grid((n + 1) * (n + 1));
      const auto at = [&](int i, int j) -> Id& { return grid[j * (n + 1) + i]; };
      const float fn = static_cast<float>(n);
      for (int j = 0; j <= n; ++j)
      {
         for (int i = 0; i <= n; ++i)
         {
            if (!j)
            {
               at(i, j) = rim[i];
            }
            else if (i == n)
            {
               at(i, j) = rim[n + j];
            }
            else if (j == n)
            {
               at(i, j) = rim[3 * n - i];
            }
            else if (!i)
            {
               at(i, j) = rim[4 * n - j];
            }
            else
            {
               // the square of half size t through the point, walked like the ring: bottom, right, top, left
               const float u = 2.f * static_cast<float>(i) / fn - 1, v = 2.f * static_cast<float>(j) / fn - 1;
               const float t = std::max(std::abs(u), std::abs(v));
               float s = 0;
               if (t > 0)
               {
                  if ((std::abs(v) >= std::abs(u)) && (v < 0))
                  {
                     s = fn * (u / t + 1) / 2;
                  }
                  else if ((std::abs(u) >= std::abs(v)) && (u > 0))
                  {
                     s = fn + fn * (v / t + 1) / 2;
                  }
                  else if (v > 0)
                  {
                     s = 2 * fn + fn * (1 - u / t) / 2;
                  }
                  else
                  {
                     s = 3 * fn + fn * (1 - v / t) / 2;
                  }
               }
               at(i, j) = point(inside(t, edge(s)));
            }
            if (i && j)
            {
               PolygonFace face{{at(i - 1, j - 1), at(i, j - 1), at(i, j), at(i - 1, j)}};
               if (flip)
               {
                  std::swap(face.corners[1], face.corners[3]);
               }
               // A quad in a corner of the grid has three points on the ring: start it at the ring's corner so its
               // diagonal runs inward, not along the ring, where a second grid on the same ring would repeat it.
               const Id ring_corners[] = {rim[0], rim[n], rim[2 * n], rim[3 * n]};
               for (int k = 1; k < 4; ++k)
               {
                  if (std::ranges::find(ring_corners, face.corners[k]) != std::end(ring_corners))
                  {
                     std::rotate(face.corners.begin(), face.corners.begin() + k, face.corners.end());
                     break;
                  }
               }
               mesh.faces.push_back(face);
            }
         }
      }
   }

   /// \brief a flat grid from `centre` out to the ring.
   void flatDisc(const Ring& rim, V3 centre)
   {
      disc(rim, [&](float t, V3 edge) { return glm::mix(centre, edge, t); });
   }

   /// \brief a grid on the sphere round `centre` whose middle is the point `radius` along unit `pole`; the ring has
   /// to lie on that sphere.
   void domeDisc(const Ring& rim, V3 centre, V3 pole, float radius)
   {
      disc(rim, [&](float t, V3 edge) { return centre + radius * slerp(pole, glm::normalize(edge - centre), t); });
   }

   /// \brief a triangle as three quads meeting at its middle, sharing the midpoints of its edges with its neighbours,
   /// so a flat-sided solid stays all quads with its sharp edges kept.
   void triangle(Id a, Id b, Id c)
   {
      const Id ab = midpoint(a, b), bc = midpoint(b, c), ca = midpoint(c, a);
      const Id middle = point((mesh.positions[a] + mesh.positions[b] + mesh.positions[c]) / 3.f);
      quad(a, ab, middle, ca);
      quad(b, bc, middle, ab);
      quad(c, ca, middle, bc);
   }

   /// \brief a flat four-sided face as four quads, sharing its edge midpoints like triangle().
   void square(Id a, Id b, Id c, Id d)
   {
      const Id corners[] = {a, b, c, d};
      const Id middle = point((mesh.positions[a] + mesh.positions[b] + mesh.positions[c] + mesh.positions[d]) / 4.f);
      for (int k = 0; k < 4; ++k)
      {
         quad(corners[k], midpoint(corners[k], corners[(k + 1) % 4]), middle, midpoint(corners[(k + 3) % 4], corners[k]));
      }
   }

   Id midpoint(Id a, Id b)
   {
      auto [it, added] = midpoints.emplace(std::minmax(a, b), 0);
      if (added)
      {
         it->second = point((mesh.positions[a] + mesh.positions[b]) / 2.f);
      }
      return it->second;
   }

   std::map<std::pair<Id, Id>, Id> midpoints;
};

/// \brief turns the faces outward if the solid came out inside out, then checks that it is closed.
Result finished(Builder& b, const char* what)
{
   if (b.mesh.triangulate().volume() < 0)
   {
      for (auto& face : b.mesh.faces)
      {
         std::swap(face.corners[1], face.corners[3]);
      }
   }
   const auto triangles = b.mesh.triangulate();
   if (b.mesh.faces.empty() || !triangles.isWatertight() || !(triangles.volume() > 0))
   {
      return std::unexpected(std::string("Invalid ") + what);
   }
   return std::move(b.mesh);
}

Result shapeMesh(const std::string& type, std::vector<glm::vec3> values, int segments)
{
   SceneObject part;
   part.shape.type_id = type;
   part.shape.values = std::move(values);
   return profileMesh(part, segments);
}

/// \brief ellipsoid.glsl: the cube sphere stretched by the three radii, so every point stays on the surface.
Result ellipsoid(glm::vec3 radii, int segments)
{
   if (glm::any(glm::lessThanEqual(radii, glm::vec3(0))))
   {
      return std::unexpected("Invalid ellipsoid radii");
   }
   auto ball = shapeMesh("sphere", {{1, 0, 0}, {0, 0, 0}, {0, 0, 0}}, segments);
   if (ball)
   {
      for (auto& p : ball->positions)
      {
         p *= radii;
      }
   }
   return ball;
}

/// \brief tube.glsl: the outer and inner walls and a flat ring of quads at each end. Either radius may be the outer
/// one; without a hole it is a cylinder.
Result tube(float radius1, float radius2, float height, int segments)
{
   const float outer = std::max(radius1, radius2), inner = std::min(radius1, radius2);
   if (!(height > 0) || !(outer > inner) || (inner < 0))
   {
      return std::unexpected("Invalid tube dimensions");
   }
   if (inner == 0)
   {
      return shapeMesh("cylinder", {{outer, 0, 0}, {height, 0, 0}}, segments);
   }
   Builder b;
   const auto outer_bottom = b.circle(outer, 0, segments), outer_top = b.circle(outer, height, segments);
   const auto inner_top = b.circle(inner, height, segments), inner_bottom = b.circle(inner, 0, segments);
   b.bridge(outer_bottom, outer_top);
   b.bridge(outer_top, inner_top);
   b.bridge(inner_top, inner_bottom);
   b.bridge(inner_bottom, outer_bottom);
   return finished(b, "tube");
}

/// \brief sphere.glsl with a hemisphere cut: a flat grid on the cut, rings up the side and, over the top eighth of a
/// turn, a grid laid on the sphere as on a cube sphere's face. Base to pivot puts the cut on the pivot.
Result cutSphere(float radius, float hemisphere, bool base_to_pivot, int segments)
{
   if (!(radius > 0) || !(hemisphere > 0) || !(hemisphere < 1))
   {
      return std::unexpected("Invalid sphere cut");
   }
   const float cut = radius * (2 * hemisphere - 1);
   const float cut_angle = std::acos(std::clamp(cut / radius, -1.f, 1.f));  // from the top
   const float dome_angle = std::min(tau / 8, cut_angle);
   const int rows = static_cast<int>(std::ceil((cut_angle - dome_angle) / (tau / static_cast<float>(segments)) - 1e-3f));
   Builder b;
   const auto rim = b.circle(radius * std::sin(cut_angle), cut, segments);
   auto last = rim;
   for (int i = 1; i <= rows; ++i)
   {
      const float angle = cut_angle - (cut_angle - dome_angle) * static_cast<float>(i) / static_cast<float>(rows);
      auto next = b.circle(radius * std::sin(angle), radius * std::cos(angle), segments);
      b.bridge(last, next);
      last = std::move(next);
   }
   b.flatDisc(rim, {0, 0, cut});
   b.domeDisc(last, V3(0), {0, 0, 1}, radius);
   if (base_to_pivot)
   {
      for (auto& p : b.mesh.positions)
      {
         p.z -= cut;
      }
   }
   return finished(b, "sphere cut");
}

/// \brief the outline of gengon.glsl's rounded polygon, counterclockwise, `count` points (a multiple of four): each
/// rounded corner gets as many points as its arc needs to look as round as a circle of `count` points the size of the
/// whole gengon, the flat sides share the rest. Corners lie towards +y and every 1/sides turn from there.
std::vector<glm::vec2> gengonOutline(int sides, float radius, float fillet, int& count)
{
   const float half = pi / static_cast<float>(sides);
   const float corner_radius = (radius * std::cos(half) - fillet) / std::cos(half);
   int arc = 0;
   if (fillet > 0)
   {
      const float step = (tau / static_cast<float>(count)) * std::sqrt(radius / fillet);
      arc = std::max(1, static_cast<int>(std::ceil(2 * half / step - 1e-3f)));
   }
   const int fewest = sides * (arc + 1);
   count = std::max(count, (fewest + 3) / 4 * 4);
   const int spare = count - sides * arc;
   std::vector<glm::vec2> outline;
   for (int k = 0; k < sides; ++k)
   {
      const float angle = pi / 2 + 2 * half * static_cast<float>(k);
      const auto centre = corner_radius * glm::vec2(direction(angle));
      for (int j = 0; j <= arc; ++j)
      {
         const float turn = angle - half + 2 * half * static_cast<float>(j) / static_cast<float>(std::max(arc, 1));
         outline.push_back(centre + fillet * glm::vec2(direction(turn)));
         if (!arc)
         {
            break;
         }
      }
      // the flat side on to the next corner's first point
      const float next = angle + 2 * half;
      const auto to = corner_radius * glm::vec2(direction(next)) + fillet * glm::vec2(direction(next - half));
      const auto from = outline.back();
      const int pieces = spare / sides + ((k < spare % sides) ? 1 : 0);
      for (int l = 1; l < pieces; ++l)
      {
         outline.push_back(glm::mix(from, to, static_cast<float>(l) / static_cast<float>(pieces)));
      }
   }
   return outline;
}

/// \brief gengon.glsl: an upright prism on a regular polygon with rounded side edges and flat ends, each end closed by
/// a flat quad grid. With the fillet as large as the polygon allows it is a cylinder.
Result gengon(float sides_value, float radius, float fillet, float height, int segments)
{
   const int sides = std::max(static_cast<int>(std::floor(sides_value + 0.5f)), 3);
   const float inradius = radius * std::cos(pi / static_cast<float>(sides));
   if (!(radius > 0) || !(height > 0) || (sides > 64))
   {
      return std::unexpected("Invalid gengon dimensions");
   }
   const float f = std::clamp(fillet, 0.f, inradius);
   if (f >= inradius)
   {
      return shapeMesh("cylinder", {{inradius, 0, 0}, {height, 0, 0}}, segments);
   }
   int count = segments;
   const auto outline = gengonOutline(sides, radius, f, count);
   Builder b;
   Ring bottom, top;
   for (const auto p : outline)
   {
      bottom.push_back(b.point({p, 0}));
   }
   for (const auto p : outline)
   {
      top.push_back(b.point({p, height}));
   }
   b.bridge(bottom, top);
   b.flatDisc(bottom, V3(0));
   b.flatDisc(top, {0, 0, height});
   return finished(b, "gengon");
}

/// \brief pyramid.glsl: the base and four sides through the apex above the base's middle, each face split into quads
/// at its middle so the sharp edges stay.
Result pyramid(float width, float depth, float height)
{
   if (!(width > 0) || !(depth > 0) || !(height > 0))
   {
      return std::unexpected("Invalid pyramid dimensions");
   }
   Builder b;
   const float x = width / 2, y = depth / 2;
   const Id corners[] = {b.point({-x, -y, 0}), b.point({x, -y, 0}), b.point({x, y, 0}), b.point({-x, y, 0})};
   const Id apex = b.point({0, 0, height});
   b.square(corners[0], corners[3], corners[2], corners[1]);
   for (int k = 0; k < 4; ++k)
   {
      b.triangle(corners[k], corners[(k + 1) % 4], apex);
   }
   return finished(b, "pyramid");
}

/// \brief octahedron.glsl: eight triangles between the points `radius` along each axis, each split into three quads.
Result octahedron(float radius)
{
   if (!(radius > 0))
   {
      return std::unexpected("Invalid octahedron radius");
   }
   Builder b;
   std::array<std::array<Id, 2>, 3> axis{};
   for (int k = 0; k < 3; ++k)
   {
      for (int side = 0; side < 2; ++side)
      {
         V3 p(0);
         p[k] = side ? -radius : radius;
         axis[k][side] = b.point(p);
      }
   }
   for (int octant = 0; octant < 8; ++octant)
   {
      const int sx = octant & 1, sy = (octant >> 1) & 1, sz = (octant >> 2) & 1;
      // counterclockwise from outside when an even number of the signs are negative
      if ((sx + sy + sz) % 2 == 0)
      {
         b.triangle(axis[0][sx], axis[1][sy], axis[2][sz]);
      }
      else
      {
         b.triangle(axis[0][sx], axis[2][sz], axis[1][sy]);
      }
   }
   return finished(b, "octahedron");
}

/// \brief rings round a round bar of `thickness` radius along a path flat in the xy plane: each path point with its
/// outward direction in that plane.
struct BarPoint
{
   V3 at;
   V3 outward;
};

int barSegments(int segments)
{
   return std::max(12, (segments / 4 + 3) / 4 * 4);
}

/// \brief link.glsl: a round bar along a stadium, two straight runs and two half turns, as one closed loop of rings.
Result chainLink(float straight, float radius, float thickness, int segments)
{
   if (!(thickness > 0) || !(radius > thickness) || (straight < 0))
   {
      return std::unexpected("Invalid chain link dimensions");
   }
   const int turn_rows = segments / 2;
   const int straight_rows =
      (straight > 0) ? std::max(1, static_cast<int>(std::lround(straight / (tau * radius / static_cast<float>(segments))))) : 0;
   std::vector<BarPoint> path;
   for (int half = 0; half < 2; ++half)
   {
      const float side = half ? -1.f : 1.f;
      for (int l = 0; l < straight_rows; ++l)
      {
         const float y = side * straight * (static_cast<float>(l) / static_cast<float>(straight_rows) - 0.5f);
         path.push_back({{side * radius, y, 0}, {side, 0, 0}});
      }
      const V3 centre(0, side * straight / 2, 0);
      for (int l = 0; l < turn_rows; ++l)
      {
         const float angle = pi * (static_cast<float>(half) + static_cast<float>(l) / static_cast<float>(turn_rows));
         path.push_back({centre + radius * direction(angle), direction(angle)});
      }
   }
   Builder b;
   std::vector<Ring> rings;
   for (const auto& p : path)
   {
      rings.push_back(b.ring(p.at, p.outward, {0, 0, 1}, thickness, barSegments(segments)));
   }
   for (size_t i = 0; i < rings.size(); ++i)
   {
      b.bridge(rings[i], rings[(i + 1) % rings.size()]);
   }
   return finished(b, "chain link");
}

/// \brief arc.glsl: part of a torus spanning `angle` degrees evenly round +y, its ends rounded by half balls laid as
/// grids on the sphere. A full turn is a torus.
Result arc(float radius1, float radius2, float angle_degrees, int segments)
{
   const float span = glm::radians(std::clamp(angle_degrees, 1.f, 360.f));
   if (!(radius2 > 0) || !(radius1 > radius2))
   {
      return std::unexpected("Invalid arc dimensions");
   }
   if (span >= tau - 1e-4f)
   {
      return shapeMesh("torus", {{radius1, 0, 0}, {radius2, 0, 0}}, segments);
   }
   const int rows = std::max(2, static_cast<int>(std::ceil(span / (tau / static_cast<float>(segments)) - 1e-3f)));
   const float first = pi / 2 - span / 2;
   Builder b;
   std::vector<Ring> rings;
   for (int i = 0; i <= rows; ++i)
   {
      const float angle = first + span * static_cast<float>(i) / static_cast<float>(rows);
      rings.push_back(b.ring(radius1 * direction(angle), direction(angle), {0, 0, 1}, radius2, barSegments(segments)));
      if (i)
      {
         b.bridge(rings[i - 1], rings[i]);
      }
   }
   const float last = first + span;
   b.domeDisc(rings.front(), radius1 * direction(first), {std::sin(first), -std::cos(first), 0}, radius2);
   b.domeDisc(rings.back(), radius1 * direction(last), {-std::sin(last), std::cos(last), 0}, radius2);
   return finished(b, "arc");
}

float value(const std::vector<glm::vec3>& values, size_t i)
{
   return values[i].x;
}
}  // namespace

std::optional<Result> primitiveMesh(const SceneObject& part, int segments)
{
   if ((part.kind != SceneObject::Kind::Shape) || !part.modifiers.empty())
   {
      return std::nullopt;
   }
   const auto& type = part.shape.type_id;
   const auto& v = part.shape.values;
   if ((type == "ellipsoid") && !v.empty())
   {
      return ellipsoid(v[0], segments);
   }
   if ((type == "tube") && (v.size() >= 3))
   {
      return tube(value(v, 0), value(v, 1), value(v, 2), segments);
   }
   if ((type == "sphere") && (v.size() >= 3) && (value(v, 1) > 0))
   {
      return cutSphere(value(v, 0), value(v, 1), value(v, 2) != 0, segments);
   }
   if ((type == "gengon") && (v.size() >= 4))
   {
      return gengon(value(v, 0), value(v, 1), value(v, 2), value(v, 3), segments);
   }
   if ((type == "pyramid") && (v.size() >= 3))
   {
      return pyramid(value(v, 0), value(v, 1), value(v, 2));
   }
   if ((type == "octahedron") && !v.empty())
   {
      return octahedron(value(v, 0));
   }
   if ((type == "link") && (v.size() >= 3))
   {
      return chainLink(value(v, 0), value(v, 1), value(v, 2), segments);
   }
   if ((type == "arc") && (v.size() >= 3))
   {
      return arc(value(v, 0), value(v, 1), value(v, 2), segments);
   }
   return std::nullopt;
}
