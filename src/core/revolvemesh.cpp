#include "core/revolvemesh.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <glm/glm.hpp>
#include <iomanip>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include "core/extrudemesh.h"
#include "core/outlinecurve.h"

namespace
{
using Point = glm::vec2;
using Ring = std::vector<uint32_t>;
constexpr float tau = 2 * std::numbers::pi_v<float>;

// Six sewn patches. Only the rounded margins receive extra loops. With
// zero core extent this becomes a cube sphere or a capsule without poles.
std::expected<PolygonMesh, std::string> boxPatches(glm::vec3 size, float fillet, float centreZ, int steps)
{
   if (glm::any(glm::lessThanEqual(size, glm::vec3(0))) || fillet < 0)
   {
      return std::unexpected("Invalid box dimensions");
   }
   const auto half = size * 0.5f;
   const float radius = std::min({fillet, half.x, half.y, half.z});
   const auto core = half - radius;
   std::array<std::vector<float>, 3> axis;
   for (int k = 0; k < 3; ++k)
   {
      auto& samples = axis[k];
      if (radius > 0)
      {
         for (int i = steps; i > 0; --i)
         {
            samples.push_back(-core[k] - radius * std::tan(tau * i / (8 * steps)));
         }
      }
      samples.push_back(-core[k]);
      if (core[k] > 0)
      {
         samples.push_back(core[k]);
      }
      if (radius > 0)
      {
         for (int i = 1; i <= steps; ++i)
         {
            samples.push_back(core[k] + radius * std::tan(tau * i / (8 * steps)));
         }
      }
   }
   PolygonMesh out;
   std::map<std::array<size_t, 3>, uint32_t> shared;
   for (int k = 0; k < 3; k++)
   {
      const int u = (k + 1) % 3, v = (k + 2) % 3;
      for (bool upper : {false, true})
      {
         auto vertex = [&](size_t x, size_t y)
         {
            std::array<size_t, 3> coord{};
            coord[k] = upper ? axis[k].size() - 1 : 0;
            coord[u] = x;
            coord[v] = y;
            auto [it, added] = shared.emplace(coord, static_cast<uint32_t>(out.positions.size()));
            if (added)
            {
               glm::vec3 p(axis[0][coord[0]], axis[1][coord[1]], axis[2][coord[2]]);
               if (radius > 0)
               {
                  const auto nearest = glm::clamp(p, -core, core);
                  p = nearest + radius * glm::normalize(p - nearest);
               }
               p.z += centreZ;
               out.positions.push_back(p);
            }
            return it->second;
         };
         for (size_t y = 1; y < axis[v].size(); ++y)
         {
            for (size_t x = 1; x < axis[u].size(); ++x)
            {
               PolygonFace face{{vertex(x - 1, y - 1), vertex(x, y - 1), vertex(x, y), vertex(x - 1, y)}};
               if (!upper)
               {
                  std::swap(face.corners[1], face.corners[3]);
               }
               out.faces.push_back(face);
            }
         }
      }
   }
   return out;
}

struct Builder
{
   int segments;
   PolygonMesh mesh;

   Ring ring(Point p)
   {
      Ring ids;
      for (int i = 0; i < segments; ++i)
      {
         float a = tau * i / segments - std::numbers::pi_v<float> * 0.75f;
         ids.push_back(static_cast<uint32_t>(mesh.positions.size()));
         mesh.positions.emplace_back(p.x * std::cos(a), p.x * std::sin(a), p.y);
      }
      return ids;
   }

   void bridge(const Ring& a, const Ring& b)
   {
      for (int i = 0; i < segments; i++)
      {
         int j = (i + 1) % segments;
         mesh.faces.push_back({{a[i], a[j], b[j], b[i]}});
      }
   }

   // Map concentric squares to circles: a small quad grid inside the rim, as an artist closes a button top, never
   // strips from one side to the other. Boundary indices reuse the exact positions of the outer ring so the cap
   // needs no welding or pole fan.
   void cap(const Ring& rim, Point edge, float centre, bool bottom)
   {
      const int n = segments / 4;
      std::vector<uint32_t> grid((n + 1) * (n + 1));
      auto at = [&](int i, int j) -> uint32_t& { return grid[j * (n + 1) + i]; };
      for (int j = 0; j <= n; j++)
      {
         for (int i = 0; i <= n; i++)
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
               float u = 2.f * i / n - 1, v = 2.f * j / n - 1;
               float t = std::max(std::abs(u), std::abs(v));
               float a = 0;
               if (t > 0)
               {
                  if (std::abs(u) >= std::abs(v))
                  {
                     a = tau * (v / u / 8 + (u < 0 ? 0.5f : 0.f));
                  }
                  else
                  {
                     a = tau * ((v < 0 ? -0.25f : 0.25f) - u / v / 8);
                  }
               }
               at(i, j) = static_cast<uint32_t>(mesh.positions.size());
               mesh.positions.emplace_back(edge.x * t * std::cos(a), edge.x * t * std::sin(a), std::lerp(centre, edge.y, t));
            }
            if (i && j)
            {
               PolygonFace face{{at(i - 1, j - 1), at(i, j - 1), at(i, j), at(i - 1, j)}};
               if (bottom)
               {
                  std::swap(face.corners[1], face.corners[3]);
               }
               mesh.faces.push_back(face);
            }
         }
      }
   }
};

// A through-bore needs two circular loops. Partition them at the rays to
// the four outer corners, then stitch each arc to its matching straight side.
std::expected<PolygonMesh, std::string> boredPlate(const SceneObject& group, int segments)
{
   if (group.children.size() != 2 || !group.modifiers.empty())
   {
      return std::unexpected("Expected a plate and cutter");
   }
   const auto& base = group.children[0];
   const auto& cut = group.children[1];
   auto plain = [](const SceneObject& o)
   {
      return o.visible && o.kind == SceneObject::Kind::Shape && o.modifiers.empty() && o.transform.rotation_degrees == glm::vec3(0) &&
             o.transform.scale == glm::vec3(1);
   };
   if (!plain(base) || !plain(cut) || cut.operation.type_id != "subtract" || base.shape.type_id != "box" ||
       cut.shape.type_id != "cylinder" || base.shape.values.size() < 3 || cut.shape.values.size() < 2)
   {
      return std::unexpected("Expected an upright cylindrical subtraction");
   }
   const auto& size = base.shape.values;
   const Point half(size[1].x / 2, size[0].x / 2);
   const float h = size[2].x, r = cut.shape.values[0].x;
   const auto delta = cut.transform.position - base.transform.position;
   if (!(r > 0 && h > 0 && delta.z < 0 && delta.z + cut.shape.values[1].x > h && std::abs(delta.x) + r < half.x &&
         std::abs(delta.y) + r < half.y))
   {
      return std::unexpected("Cutter does not pass through the plate");
   }
   const Point corners[] = {{-half.x, -half.y}, {half.x, -half.y}, {half.x, half.y}, {-half.x, half.y}};
   Builder b{segments, {}};
   Ring outer, inner;
   for (int side = 0; side < 4; ++side)
   {
      const auto a = corners[side] - Point(delta), d = corners[(side + 1) % 4] - Point(delta);
      const float start = std::atan2(a.y, a.x);
      float arc = std::atan2(d.y, d.x) - start;
      if (arc < 0)
      {
         arc += tau;
      }
      for (int i = 0; i < segments / 4; i++)
      {
         float angle = start + arc * (4.f * i / segments);
         Point dir(std::cos(angle), std::sin(angle));
         const int axis = side % 2 == 0 ? 1 : 0;
         Point outside = i == 0 ? a : dir * (a[axis] / dir[axis]);
         auto vertex = [&](Point p)
         {
            b.mesh.positions.push_back(base.transform.position + glm::vec3(Point(delta) + p, 0));
            return static_cast<uint32_t>(b.mesh.positions.size() - 1);
         };
         outer.push_back(vertex(outside));
         inner.push_back(vertex(r * dir));
      }
   }
   auto upper = [&](Ring ids)
   {
      for (auto& id : ids)
      {
         const auto p = b.mesh.positions[id];
         id = static_cast<uint32_t>(b.mesh.positions.size());
         b.mesh.positions.push_back(p + glm::vec3(0, 0, h));
      }
      return ids;
   };
   auto outside = upper(outer), inside = upper(inner);
   b.bridge(outer, outside);
   b.bridge(outside, inside);
   b.bridge(inside, inner);
   b.bridge(inner, outer);
   return std::move(b.mesh);
}

// Invert the smooth intersection of the spherical crown and circular
// wall in steam_deck_abxy.glsl. B has an off-axis crown, not a tilted base.
PolygonMesh buttonCluster(int segments)
{
   Builder b{segments, {}};
   for (Point offset : {Point(0, -8.75f), Point(8.75f, 0), Point(-8.75f, 0), Point(0, 8.75f)})
   {
      const bool asymmetric = offset.x > 0;
      const float radius = asymmetric ? 8.f : 11.f;
      const float peak = asymmetric ? 1.934f : 2.5f;
      const Point shift = asymmetric ? Point(-1.72f, 0.1f) : Point(0);
      const auto begin = b.mesh.positions.size();
      auto last = b.ring({4.37f, -3.6f});
      b.cap(last, {4.37f, -3.6f}, -3.6f, true);
      const auto crown = b.mesh.positions.size();
      // The rounded crown edge: five rings, or two when the buttons are drawn with the fewest segments.
      const auto crown_rings = segments <= 8 ? std::vector<float>{4.37f, 3.47f} : std::vector<float>{4.37f, 4.32f, 4.17f, 3.92f, 3.47f};
      for (float r : crown_rings)
      {
         auto next = b.ring({r, 0});
         b.bridge(last, next);
         last = std::move(next);
      }
      b.cap(last, {3.47f, 0}, 0, false);
      for (size_t i = begin; i < b.mesh.positions.size(); ++i)
      {
         auto& p = b.mesh.positions[i];
         if (i >= crown)
         {
            const auto delta = Point(p) - shift;
            const float blend = std::max(0.f, std::sqrt(0.9f) - std::sqrt(std::max(0.f, 4.37f - glm::length(Point(p)))));
            const float shell = radius - blend * blend;
            p.z = peak - radius + std::sqrt(shell * shell - glm::dot(delta, delta));
         }
         p += glm::vec3(offset, 0);
      }
   }
   return std::move(b.mesh);
}

// Clip the closed profile against radius zero. A solid needs a single
// continuous outer chain. Multiple crossings can represent separate shells.
std::expected<std::vector<Point>, std::string> profile(const SceneObject& o)
{
   const auto& shape = o.shape;
   // Piecewise linear samples of the boot, neck, flare and dish in steam_deck_stick.glsl.
   if (shape.type_id == "steam_deck_stick" && o.modifiers.empty())
   {
      std::vector<Point> path{{0, -1.2f}, {14.45f, -1.2f}, {14.45f, 0}};
      for (int i = 0; i <= 6; ++i)
      {
         float t = i / 6.f;
         path.emplace_back(14.2f - 4.5f * t, 4.4f * t * t * (3 - 2 * t));
      }
      path.insert(
         path.end(),
         {{9.4f, 4.4f},
          {9, 3.99f},
          {8.6f, 3.58f},
          {7.609f, 3.58f},
          {6.565f, 4.3f},
          {6.275f, 4.5f},
          {4.775f, 5.25f},
          {4.7285f, 5.25f},
          {4.7285f, 8.0642f}}
      );
      for (float z : {8.14f, 8.26f, 8.45f, 8.7f, 9.45f})
      {
         path.emplace_back(4.7285f + 3.3056f * (1 - std::exp(-2.907f * (z - 8.0642f))), z);
      }
      path.insert(
         path.end(),
         {{8.05f, 9.45f}, {7.4f, 11.4f}, {7.175f, 11.901f}, {6.95f, 12.14f}, {6.5f, 12.16f}, {4.5f, 11.8163f}, {2.5f, 11.5976f}, {0, 11.5f}}
      );
      return path;
   }
   if (shape.type_id == "cone" && o.modifiers.empty() && shape.values.size() >= 3)
   {
      const float a = shape.values[0].x, b = shape.values[1].x, h = shape.values[2].x;
      if (a > 0 && b > 0 && h > 0)
      {
         return std::vector<Point>{{0, 0}, {a, 0}, {b, h}, {0, h}};
      }
   }
   if (shape.type_id == "cylinder" && o.modifiers.empty() && shape.values.size() >= 2)
   {
      float r = shape.values[0].x, h = shape.values[1].x;
      if (r <= 0 || h <= 0)
      {
         return std::unexpected("Empty cylinder");
      }
      return std::vector<Point>{{0, 0}, {r, 0}, {r, h}, {0, h}};
   }
   if (shape.type_id == "chamfer_cyl" && o.modifiers.empty() && shape.values.size() >= 3)
   {
      // chamfer_cyl.glsl: a cylinder whose top and bottom rims are rounded with radius `fillet`.
      const float r = shape.values[0].x, h = shape.values[1].x;
      const float fillet = std::min({shape.values[2].x, r, 0.5f * h});
      if (r <= 0 || h <= 0)
      {
         return std::unexpected("Empty cylinder");
      }
      constexpr int arc_steps = 2;
      std::vector<Point> path{{0, 0}};
      const auto arc = [&](Point centre, float from)
      {
         for (int i = 0; i <= arc_steps; ++i)
         {
            const float angle = from + 0.25f * tau * static_cast<float>(i) / arc_steps;
            path.push_back(centre + fillet * Point(std::cos(angle), std::sin(angle)));
         }
      };
      if (fillet > 0)
      {
         arc({r - fillet, fillet}, -0.25f * tau);
         arc({r - fillet, h - fillet}, 0.f);
      }
      else
      {
         path.insert(path.end(), {{r, 0}, {r, h}});
      }
      path.emplace_back(0, h);
      // A fillet as large as the radius starts and ends its arcs on the axis.
      path.erase(std::unique(path.begin(), path.end(), [](Point a, Point b) { return glm::distance(a, b) < 1e-6f; }), path.end());
      return path;
   }
   if (shape.type_id != "outline" || o.modifiers.size() != 1 || o.modifiers[0].type_id != "revolve" || !o.modifiers[0].enabled)
   {
      return std::unexpected("Expected a cylinder, torus or revolved outline");
   }
   const auto& args = o.modifiers[0].values;
   if (args.size() < 2 || args[1].x != 360.f)
   {
      return std::unexpected("Only complete revolutions are supported");
   }
   std::vector<Point> loop;
   for (const auto& piece : outlinecurve::pieces(shape.points))
   {
      auto points = outlinecurve::sample(piece, tau / 48);
      for (size_t i = 0; i + 1 < points.size(); ++i)
      {
         loop.emplace_back(points[i].x + args[0].x, points[i].y);
      }
   }
   std::vector<Point> chain;
   for (size_t i = 0; i < loop.size(); i++)
   {
      auto a = loop[i], b = loop[(i + 1) % loop.size()];
      if (a.x > 0 || b.x <= 0)
      {
         continue;
      }
      if (!chain.empty())
      {
         return std::unexpected("Multiple axis crossings");
      }
      chain.emplace_back(0, std::lerp(a.y, b.y, -a.x / (b.x - a.x)));
      for (size_t k = 1; k <= loop.size(); k++)
      {
         a = loop[(i + k) % loop.size()];
         b = loop[(i + k + 1) % loop.size()];
         if (chain.back() != a)
         {
            chain.push_back(a);
         }
         if (b.x <= 0)
         {
            chain.emplace_back(0, std::lerp(a.y, b.y, a.x / (a.x - b.x)));
            break;
         }
      }
   }
   if (chain.size() < 4 || chain.front().y == chain.back().y)
   {
      return std::unexpected("Expected one solid profile spanning the axis");
   }
   if (chain.front().y > chain.back().y)
   {
      std::reverse(chain.begin(), chain.end());
   }
   return chain;
}

float widest(const std::vector<Point>& path)
{
   return std::ranges::max(path, {}, [](Point p) { return p.x; }).x;
}

/// \brief drops the profile points that lie closer to the line through their neighbours than the rings' own chord
/// error, so the profile is as fine as the rings and no finer: a small part gets few rings. Keeps the points on the
/// axis and the cap rims.
std::vector<Point> simplified(const std::vector<Point>& path, int segments)
{
   const float tolerance = widest(path) * (1 - std::cos(std::numbers::pi_v<float> / static_cast<float>(segments)));
   std::vector<bool> keep(path.size(), false);
   keep.front() = keep[1] = keep[path.size() - 2] = keep.back() = true;
   auto split = [&](auto&& self, size_t first, size_t last) -> void
   {
      float farthest = 0;
      size_t at = first;
      const Point along = path[last] - path[first];
      const float length = glm::length(along);
      for (size_t i = first + 1; i < last; ++i)
      {
         const Point offset = path[i] - path[first];
         const float distance = length > 0 ? std::abs(along.x * offset.y - along.y * offset.x) / length : glm::length(offset);
         if (distance > farthest)
         {
            farthest = distance;
            at = i;
         }
      }
      if (farthest > tolerance)
      {
         keep[at] = true;
         self(self, first, at);
         self(self, at, last);
      }
   };
   split(split, 1, path.size() - 2);
   std::vector<Point> result;
   for (size_t i = 0; i < path.size(); ++i)
   {
      if (keep[i])
      {
         result.push_back(path[i]);
      }
   }
   return result;
}
}  // namespace

std::optional<float> profileRadius(const SceneObject& part)
{
   const auto& values = part.shape.values;
   const auto& type = part.shape.type_id;
   if (part.kind == SceneObject::Kind::Group)
   {
      return std::nullopt;  // a bored plate: its bores are not known here
   }
   if (part.modifiers.empty())
   {
      // The corner radii of the rounded panels in profileMesh.
      static const std::map<std::string, float, std::less<>> panels{
         {"steam_deck_led", 0.55f},
         {"steam_deck_dpad", 11.05f},
         {"steam_deck_abxy", 4.37f},
         {"steam_deck_glass", 3.95f},
         {"steam_deck_display", 1.2f},
         {"steam_deck_trackpad", 3.2f},
         {"steam_deck_pill_small", 1.7f},
         {"steam_deck_pill_wide", 3.2f}
      };
      if (const auto panel = panels.find(type); panel != panels.end())
      {
         return panel->second;
      }
      if (((type == "sphere") || (type == "capsule")) && !values.empty())
      {
         return values[0].x;
      }
      if ((type == "chamfer_box") && (values.size() >= 4) && (values[3].x > 0))
      {
         return values[3].x;
      }
      if ((type == "torus") && (values.size() >= 2))
      {
         return values[0].x + values[1].x;
      }
   }
   if ((part.modifiers.size() == 1) && (part.modifiers.front().type_id == "extrude"))
   {
      if ((type == "circle") && !values.empty())
      {
         return values[0].x;
      }
      if ((type == "rectangle") && (values.size() >= 2) && (values[1].x > 0))
      {
         return values[1].x;
      }
      return std::nullopt;
   }
   if (auto path = profile(part))
   {
      return widest(*path);
   }
   return std::nullopt;
}

int segmentsForSize(float radius, float quad_size)
{
   // Rim edges about one quad long. The rim then strays from the true circle by at most an eighth of a quad
   // (radius * (1 - cos(pi / n)) with n >= 2 pi radius / quad_size), so the outline reads as round.
   constexpr int fewest = 8, most = 96;
   if (!(radius > 0) || !(quad_size > 0))
   {
      return fewest;
   }
   const float around = std::numbers::pi_v<float> * 2 * radius / quad_size;
   const int rounded_up = static_cast<int>(std::ceil(std::min(around, static_cast<float>(most)) / 8)) * 8;
   return std::clamp(rounded_up, fewest, most);
}

std::expected<PolygonMesh, std::string> revolveMesh(const SceneObject& object, int segments)
{
   if (segments < 8 || segments > 512 || segments % 8)
   {
      return std::unexpected("Segments must be a multiple of eight from 8 to 512");
   }
   Builder b{segments, {}};
   const auto& s = object.shape;
   if (s.type_id == "torus" && object.modifiers.empty() && s.values.size() >= 2)
   {
      const float major = s.values[0].x, minor = s.values[1].x;
      if (major <= minor || minor <= 0)
      {
         return std::unexpected("Expected a ring torus");
      }
      const auto first = b.ring({major + minor, 0});
      auto last = first;
      const int count = std::max(12, segments / 4);
      for (int i = 1; i < count; i++)
      {
         float a = tau * i / count;
         auto next = b.ring({major + minor * std::cos(a), minor * std::sin(a)});
         b.bridge(last, next);
         last = std::move(next);
      }
      b.bridge(last, first);
   }
   else
   {
      auto path = profile(object);
      if (!path)
      {
         return std::unexpected(path.error());
      }
      const auto p = simplified(*path, segments);
      auto last = b.ring(p[1]);
      b.cap(last, p[1], p.front().y, true);
      for (size_t i = 2; i + 1 < p.size(); i++)
      {
         auto next = b.ring(p[i]);
         b.bridge(last, next);
         last = std::move(next);
      }
      b.cap(last, p[p.size() - 2], p.back().y, false);
   }
   const auto triangles = b.mesh.triangulate();
   if (!triangles.isWatertight() || !(triangles.volume() > 0))
   {
      return std::unexpected("Invalid revolved solid");
   }
   return std::move(b.mesh);
}

namespace
{
/// \brief keeps the ends of an open path and every point that strays more than `tolerance` from the line through the
/// points kept round it.
std::vector<Point> keptPoints(const std::vector<Point>& path, float tolerance)
{
   std::vector<bool> keep(path.size(), false);
   keep.front() = keep.back() = true;
   const auto split = [&](const auto& self, size_t first, size_t last) -> void
   {
      float farthest = 0;
      size_t at = first;
      const Point along = path[last] - path[first];
      const float length = glm::length(along);
      for (size_t i = first + 1; i < last; ++i)
      {
         const Point offset = path[i] - path[first];
         const float distance = (length > 0) ? std::abs(along.x * offset.y - along.y * offset.x) / length : glm::length(offset);
         if (distance > farthest)
         {
            farthest = distance;
            at = i;
         }
      }
      if (farthest > tolerance)
      {
         keep[at] = true;
         self(self, first, at);
         self(self, at, last);
      }
   };
   split(split, 0, path.size() - 1);
   std::vector<Point> result;
   for (size_t i = 0; i < path.size(); ++i)
   {
      if (keep[i])
      {
         result.push_back(path[i]);
      }
   }
   return result;
}

/// \brief keptPoints for a closed loop: it is split at the point farthest from its first.
std::vector<Point> keptLoopPoints(const std::vector<Point>& loop, float tolerance)
{
   size_t far = 0;
   for (size_t i = 1; i < loop.size(); ++i)
   {
      if (glm::distance(loop[i], loop[0]) > glm::distance(loop[far], loop[0]))
      {
         far = i;
      }
   }
   std::vector<Point> first(loop.begin(), loop.begin() + static_cast<std::ptrdiff_t>(far) + 1);
   std::vector<Point> second(loop.begin() + static_cast<std::ptrdiff_t>(far), loop.end());
   second.push_back(loop[0]);
   auto result = keptPoints(first, tolerance);
   const auto rest = keptPoints(second, tolerance);
   result.insert(result.end(), rest.begin() + 1, rest.end() - 1);
   return result;
}
}  // namespace

std::expected<PolygonMesh, std::string>
revolveOutline(const std::vector<std::vector<glm::vec2>>& chains, const std::vector<std::vector<glm::vec2>>& loops, int segments)
{
   if (segments < 8 || segments > 512 || segments % 8)
   {
      return std::unexpected("Segments must be a multiple of eight from 8 to 512");
   }
   float widest_ring = 0;
   for (const auto* outlines : {&chains, &loops})
   {
      for (const auto& outline : *outlines)
      {
         widest_ring = std::max(widest_ring, widest(outline));
      }
   }
   const float tolerance = widest_ring * (1 - std::cos(std::numbers::pi_v<float> / static_cast<float>(segments)));
   PolygonMesh all;
   const auto append = [&](const PolygonMesh& part)
   {
      const auto offset = static_cast<uint32_t>(all.positions.size());
      all.positions.insert(all.positions.end(), part.positions.begin(), part.positions.end());
      for (auto face : part.faces)
      {
         for (auto& corner : face.corners)
         {
            corner += offset;
         }
         all.faces.push_back(face);
      }
   };
   for (const auto& chain : chains)
   {
      const auto p = keptPoints(chain, tolerance);
      if (p.size() < 3)
      {
         return std::unexpected("Outline too short to turn");
      }
      Builder b{segments, {}};
      auto last = b.ring(p[1]);
      b.cap(last, p[1], p.front().y, true);
      for (size_t i = 2; i + 1 < p.size(); ++i)
      {
         auto next = b.ring(p[i]);
         b.bridge(last, next);
         last = std::move(next);
      }
      b.cap(last, p[p.size() - 2], p.back().y, false);
      append(b.mesh);
   }
   for (const auto& loop : loops)
   {
      const auto p = keptLoopPoints(loop, tolerance);
      if (p.size() < 3)
      {
         return std::unexpected("Outline too short to turn");
      }
      Builder b{segments, {}};
      const auto first = b.ring(p[0]);
      auto last = first;
      for (size_t i = 1; i < p.size(); ++i)
      {
         auto next = b.ring(p[i]);
         b.bridge(last, next);
         last = std::move(next);
      }
      b.bridge(last, first);
      append(b.mesh);
   }
   const auto triangles = all.triangulate();
   if (all.faces.empty() || !triangles.isWatertight() || !(triangles.volume() > 0))
   {
      return std::unexpected("Invalid turned solid");
   }
   return all;
}

std::expected<PolygonMesh, std::string> profileMesh(const SceneObject& part, int segments)
{
   if (segments < 8 || segments > 512 || segments % 8)
   {
      return std::unexpected("Invalid profile segment count");
   }
   if (part.kind == SceneObject::Kind::Group)
   {
      return boredPlate(part, segments);
   }
   const auto& values = part.shape.values;
   const auto& type = part.shape.type_id;
   if (part.modifiers.empty())
   {
      if ((type == "box" && values.size() >= 3) || (type == "chamfer_box" && values.size() >= 4))
      {
         return boxPatches({values[1].x, values[0].x, values[2].x}, type == "box" ? 0.f : values[3].x, values[2].x / 2, segments / 8);
      }
      if (type == "sphere" && values.size() >= 3 && values[1].x == 0)
      {
         return boxPatches(glm::vec3(2 * values[0].x), values[0].x, values[2].x ? values[0].x : 0.f, segments / 8);
      }
      if (type == "capsule" && values.size() >= 2)
      {
         float width = 2 * values[0].x, height = std::max(width, values[1].x);
         return boxPatches({width, width, height}, width / 2, height / 2, segments / 8);
      }
   }
   if (part.modifiers.size() == 1 && part.modifiers.front().type_id == "extrude")
   {
      const auto& mod = part.modifiers.front();
      const auto& args = mod.values;
      if (mod.enabled && args.size() >= 4 && args[2].x == 0 && args[0].x > 0)
      {
         const float h = args[0].x, z = args[3].x ? -h / 2 : 0.f;
         if (type == "rectangle" && values.size() >= 2)
         {
            const auto size = glm::vec2(values[0]);
            if (values[1].x == 0 && args[1].x == 0)
            {
               return boxPatches({size, h}, 0, z + h / 2, 1);
            }
            if (values[1].x > args[1].x && args[1].x >= 0 && args[1].x < h / 2 && size.x > 2 * values[1].x && size.y >= 2 * values[1].x)
            {
               return roundedPanel(size, values[1].x, z, z + h, args[1].x, segments <= 8);
            }
         }
         if (type == "circle" && !values.empty() && args[1].x == 0)
         {
            SceneObject cylinder;
            cylinder.shape.type_id = "cylinder";
            cylinder.shape.values = {values[0], args[0]};
            auto result = revolveMesh(cylinder, segments);
            if (result)
            {
               for (auto& p : result->positions)
               {
                  p.z += z;
               }
            }
            return result;
         }
      }
      return extrudeMesh(part);
   }
   // Match the rounded extrusion dimensions in library/primitives/steam_deck_*.glsl.
   if (part.modifiers.empty())
   {
      const bool coarse = segments <= 8;
      if (type == "steam_deck_abxy")
      {
         return buttonCluster(std::min(segments, 24));
      }
      if (type == "steam_deck_dpad")
      {
         return deckCross(coarse);
      }
      if (type == "steam_deck_led")
      {
         auto panel = roundedPanel({1.75f, 1.5f}, 0.55f, -0.2f, 0.12f, 0.02f, coarse);
         if (panel)
         {
            for (auto& p : panel->positions)
            {
               p = {p.x, p.z, -p.y};
            }
         }
         return panel;
      }
      if (type == "steam_deck_glass")
      {
         return roundedPanel({173.8f, 106.7f}, 3.95f, -1, 0, 0.15f, coarse);
      }
      if (type == "steam_deck_display")
      {
         return roundedPanel({151.7f, 95.2f}, 1.2f, -0.2f, 0.05f, 0.02f, coarse);
      }
      if (type == "steam_deck_trackpad")
      {
         return roundedPanel({32.3f, 32.3f}, 3.2f, -1, 0.8f, 0.22f, coarse);
      }
      if (type == "steam_deck_pill_small")
      {
         return roundedPanel({8.6f, 3.4f}, 1.7f, -3.5f, 1.24f, 0.35f, coarse);
      }
      if (type == "steam_deck_pill_wide")
      {
         return roundedPanel({16.04f, 6.4f}, 3.2f, -1.5f, 0.40f, 0.15f, coarse);
      }
   }
   return revolveMesh(part, segments);
}

namespace
{
/// \brief the height range of a plain extruded rectangle in its own space, or nothing for other shapes.
std::optional<std::pair<float, float>> extrudedRectangle(const SceneObject& o)
{
   if ((o.kind != SceneObject::Kind::Shape) || (o.shape.type_id != "rectangle") || (o.shape.values.size() < 2) || (o.modifiers.size() != 1))
   {
      return std::nullopt;
   }
   const auto& extrude = o.modifiers.front();
   const auto& args = extrude.values;
   if (!extrude.enabled || (extrude.type_id != "extrude") || (args.size() < 4) || (args[2].x != 0) || (args[0].x <= 0))
   {
      return std::nullopt;
   }
   const float bottom = args[3].x ? -args[0].x / 2 : 0.f;
   return std::pair{bottom, bottom + args[0].x};
}

/// \brief signed distance from a point to a rounded rectangle centred on the origin.
float roundedRectangleDistance(glm::vec2 p, glm::vec2 half, float radius)
{
   const auto q = glm::abs(p) - half + radius;
   return glm::length(glm::max(q, 0.f)) + std::min(std::max(q.x, q.y), 0.f) - radius;
}
}  // namespace

std::expected<PolygonMesh, std::string> windowedProfileMesh(const SceneObject& panel, const SceneObject& window, float edge)
{
   const auto height = extrudedRectangle(panel);
   const auto cut = extrudedRectangle(window);
   if (!height || !cut || (window.operation.type_id != "subtract") || (window.modifiers.front().values[1].x != 0) ||
       (window.transform.rotation_degrees != panel.transform.rotation_degrees) || (window.transform.scale != panel.transform.scale))
   {
      return std::unexpected("Expected a panel and a rectangular window cut with sharp walls");
   }
   const auto size = glm::vec2(panel.shape.values[0]);
   const float radius = panel.shape.values[1].x, bevel = panel.modifiers.front().values[1].x;
   // Both turn and scale alike, so the window's offset in the panel's space places it.
   const auto offset = glm::vec3(glm::inverse(panel.transform.toParent()) * glm::vec4(window.transform.position, 1));
   const auto half = glm::vec2(window.shape.values[0]) / 2.f;
   const PanelWindow hole{
      glm::vec2(offset) - half, glm::vec2(offset) + half, std::max(offset.z + cut->first, height->first), window.shape.values[1].x
   };
   constexpr float margin = 1e-3f;
   if ((offset.z + cut->second < height->second) || (hole.floor >= height->second))
   {
      return std::unexpected("The window does not open the panel's top");
   }
   for (const auto corner : {hole.min, hole.max, glm::vec2(hole.min.x, hole.max.y), glm::vec2(hole.max.x, hole.min.y)})
   {
      if (roundedRectangleDistance(corner, size / 2.f, radius) > -(bevel + margin))
      {
         return std::unexpected("The window reaches the panel's edge");
      }
   }
   return windowedPanel(size, radius, height->first, height->second, bevel, hole, edge);
}

std::expected<size_t, std::string>
writeRevolvedParts(std::ostream& out, Scene& scene, const std::vector<int>& ids, int segments, const std::string& material_file)
{
   if (ids.empty())
   {
      return std::unexpected("Select at least one part");
   }
   std::ostringstream data;
   if (!material_file.empty())
   {
      data << "mtllib " << material_file << "\n";
   }
   data << std::setprecision(9);
   std::set<int> selected;
   ObjWriter writer;
   size_t total = 0;
   for (int id : ids)
   {
      const auto* o = scene.find(id);
      if (!o || !selected.insert(id).second)
      {
         return std::unexpected("Unknown or duplicate object ID");
      }
      for (auto* parent = scene.parentOf(id); parent; parent = scene.parentOf(parent->id))
      {
         if (!parent->modifiers.empty())
         {
            return std::unexpected("Parent modifiers are unsupported");
         }
      }
      auto part = *o;
      std::erase_if(part.modifiers, [](const auto& mod) { return !mod.enabled; });
      glm::ivec3 count(1);
      glm::vec3 spacing(0);
      if (!part.modifiers.empty() && part.modifiers.back().type_id == "array_grid")
      {
         const auto& args = part.modifiers.back().values;
         if (args.size() < 2)
         {
            return std::unexpected("Incomplete array settings");
         }
         const auto copies = glm::max(glm::floor(args[0] + 0.5f), glm::vec3(1));
         if (!(copies.x * copies.y * copies.z <= 4096))
         {
            return std::unexpected("Too many array copies");
         }
         count = glm::ivec3(copies);
         spacing = args[1];
         part.modifiers.pop_back();
      }
      glm::mat4 local(1);
      if (part.modifiers.size() == 2 && part.modifiers.front().type_id == "transform_2d" && part.modifiers.back().type_id == "extrude")
      {
         const auto& args = part.modifiers.front().values;
         if (args.size() < 2)
         {
            return std::unexpected("Incomplete profile transform");
         }
         Transform transform;
         transform.position = {args[0].x, args[0].y, 0};
         transform.rotation_degrees.z = args[1].x;
         local = transform.toParent();
         part.modifiers.erase(part.modifiers.begin());
      }
      if (part.shape.type_id == "circle" && part.shape.values.size() == 1 && part.modifiers.size() == 1 &&
          part.modifiers[0].type_id == "extrude")
      {
         const auto& args = part.modifiers[0].values;
         if (args.size() < 4 || args[1].x != 0 || args[2].x != 0)
         {
            return std::unexpected("Unsupported circle extrusion");
         }
         if (args[3].x != 0)
         {
            local[3].z -= args[0].x / 2;
         }
         part.shape.type_id = "cylinder";
         part.shape.values.push_back(args[0]);
         part.modifiers.clear();
      }
      auto base = profileMesh(part, segments);
      if (!base)
      {
         return std::unexpected(o->name + ": " + base.error());
      }
      const auto placement = scene.worldMatrix(id);
      for (int z = 0; z < count.z; z++)
      {
         for (int y = 0; y < count.y; y++)
         {
            for (int x = 0; x < count.x; x++)
            {
               auto m = base;
               Transform shift;
               shift.position = spacing * (glm::vec3(x, y, z) - 0.5f * glm::vec3(count - 1));
               const auto world = placement * shift.toParent() * local;
               auto name = o->name;
               if (count != glm::ivec3(1))
               {
                  name += "_" + std::to_string(x) + "_" + std::to_string(y) + "_" + std::to_string(z);
               }
               if (!writer.append(data, *m, world, id, name, !material_file.empty()))
               {
                  return std::unexpected("Invalid OBJ geometry");
               }
               total += m->faces.size();
            }
         }
      }
   }
   if (!(out << data.str()))
   {
      return std::unexpected("Could not write OBJ");
   }
   return total;
}

std::expected<void, std::string> saveObjWithMaterials(
   const std::filesystem::path& path,
   const Scene& scene,
   const NodeLibrary& library,
   std::vector<std::pair<int, PolygonMesh>> parts
)
{
   auto mtl = path;
   mtl.replace_extension(".mtl");
   std::ostringstream data;
   data << "mtllib " << mtl.filename().string() << "\n";
   ObjWriter writer;
   std::vector<int> ids;
   for (auto& [id, mesh] : parts)
   {
      const std::string name = scene.find(id)->name;
      if (!writer.append(data, mesh, glm::mat4(1), id, name, true))
      {
         return std::unexpected("Could not encode " + name + ".");
      }
      ids.push_back(id);
   }
   std::ofstream materials(mtl);
   writePartMaterials(materials, scene, library, ids);
   materials.close();
   if (!materials)
   {
      return std::unexpected("Could not write " + mtl.string() + ".");
   }
   std::ofstream file(path);
   file << data.str();
   file.close();
   if (!file)
   {
      return std::unexpected("Could not write " + path.string() + ".");
   }
   return {};
}

namespace
{
/// \brief the object whose material stands for `object`: itself if it has material layers, otherwise the first shape
/// below it that has some (a group carries no material of its own), otherwise itself.
const SceneObject& materialSource(const SceneObject& object)
{
   if (!object.material.empty())
   {
      return object;
   }
   for (const auto& child : object.children)
   {
      if (!child.visible)
      {
         continue;
      }
      const auto& source = materialSource(child);
      if (!source.material.empty())
      {
         return source;
      }
   }
   return object;
}
}  // namespace

std::string partMaterialDescription(const Scene& scene, const NodeLibrary& library, int id)
{
   const auto* found = scene.find(id);
   if (!found)
   {
      return {};
   }
   const auto& part = materialSource(*found);
   glm::vec3 color(0.75f), emission(0);
   float roughness = 0.5f, metallic = 0, strength = 0;
   for (const auto& layer : part.material)
   {
      if (!layer.look.enabled)
      {
         continue;
      }
      const auto* type = library.find(layer.look.type_id);
      if (!type)
      {
         continue;
      }
      for (size_t i = 0; i < type->parameters.size(); ++i)
      {
         const auto& spec = type->parameters[i];
         const auto v = i < layer.look.values.size() ? layer.look.values[i] : spec.default_value;
         if (spec.name == "color")
         {
            color = v;
         }
         if (spec.name == "roughness")
         {
            roughness = std::clamp(v.x, 0.f, 1.f);
         }
         if (spec.name == "metallic")
         {
            metallic = std::clamp(v.x, 0.f, 1.f);
         }
         if (spec.name == "strength")
         {
            strength = v.x;
         }
      }
      // MTL cannot evaluate the procedural screen artwork.
      if (type->id == "screen")
      {
         color = {0.012f, 0.017f, 0.022f};
         roughness = 0.16f;
      }
      if (type->id == "glow")
      {
         emission = color * strength;
         color *= 0.2f;
      }
      break;
   }
   std::ostringstream out;
   const auto rgb = [&](const char* name, glm::vec3 v) { out << name << " " << v.x << " " << v.y << " " << v.z << "\n"; };
   rgb("Kd", color);
   rgb("Ks", glm::mix(glm::vec3(0.04f), color, metallic));
   rgb("Ke", emission);
   out << "Ns " << std::min(1000.f, 2.f / std::max(0.001f, roughness * roughness) - 2.f) << "\nPr " << roughness << "\nPm " << metallic
       << "\nillum 2\n";
   return out.str();
}

void writePartMaterials(std::ostream& out, const Scene& scene, const NodeLibrary& library, const std::vector<int>& ids)
{
   for (int id : ids)
   {
      if (!scene.find(id))
      {
         continue;
      }
      out << "newmtl part_" << id << "\n" << partMaterialDescription(scene, library, id) << "\n";
   }
}

bool ObjWriter::append(std::ostream& data, PolygonMesh& mesh, const glm::mat4& world, int id, std::string name, bool materials)
{
   data << std::setprecision(9);
   const float det = glm::determinant(glm::mat3(world));
   if (det == 0)
   {
      return false;
   }
   data << "o " << names.take(std::move(name)) << "\n";
   if (materials)
   {
      data << "usemtl part_" << id << "\n";
   }
   for (auto& p : mesh.positions)
   {
      p = glm::vec3(world * glm::vec4(p, 1));
      data << "v " << p.x << " " << p.y << " " << p.z << "\n";
   }
   // Smooth within a patch and split corner normals across sharp changes.
   std::vector<size_t> smooth(mesh.positions.size());
   std::vector<std::vector<glm::vec3>> adjacent(mesh.positions.size());
   std::vector<glm::vec3> normals;
   for (auto& f : mesh.faces)
   {
      auto& v = f.corners;
      const bool quad = f.quad();
      if (det < 0)
      {
         if (quad)
         {
            std::swap(v[1], v[3]);
         }
         else
         {
            std::swap(v[0], v[1]);
         }
      }
      const auto& p = mesh.positions;
      const auto n = glm::normalize(glm::cross(p[v[2]] - p[v[0]], p[v[3]] - p[v[1]]));
      if (!std::isfinite(n.x))
      {
         return false;
      }
      normals.push_back(n);
      for (auto i : std::span(v).first(quad ? 4 : 3))
      {
         adjacent[i].push_back(n);
      }
   }
   for (size_t t = 0; t < mesh.faces.size(); t++)
   {
      std::array<size_t, 4> refs;
      int corner = 0;
      for (auto i : std::span(mesh.faces[t].corners).first(mesh.faces[t].cornerCount()))
      {
         if (smooth[i])
         {
            refs[corner++] = smooth[i];
            continue;
         }
         bool all = true;
         glm::vec3 sum(0);
         for (auto n : adjacent[i])
         {
            if (glm::dot(n, normals[t]) > std::cos(glm::radians(40.f)))
            {
               sum += n;
            }
            else
            {
               all = false;
            }
         }
         if (all &&
             std::ranges::all_of(
                adjacent[i],
                [&](glm::vec3 a)
                { return std::ranges::all_of(adjacent[i], [&](glm::vec3 b) { return glm::dot(a, b) > std::cos(glm::radians(40.f)); }); }
             ))
         {
            smooth[i] = nid;
         }
         refs[corner++] = nid++;
         auto n = glm::normalize(sum);
         data << "vn " << n.x << " " << n.y << " " << n.z << "\n";
      }
      corner = 0;
      data << "f";
      for (auto i : std::span(mesh.faces[t].corners).first(mesh.faces[t].cornerCount()))
      {
         data << " " << offset + i << "//" << refs[corner++];
      }
      data << "\n";
   }
   offset += mesh.positions.size();

   return data.good();
}
