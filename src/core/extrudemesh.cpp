#include "core/extrudemesh.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>

#include <numbers>
#include "core/outlinecurve.h"

namespace
{
using P = glm::vec2;
using Id = uint32_t;
using Side = std::vector<Id>;
constexpr float quarter = std::numbers::pi_v<float> / 2;

struct Builder
{
   PolygonMesh mesh;
   Id point(P p, float z)
   {
      mesh.positions.emplace_back(p, z);
      return static_cast<Id>(mesh.positions.size() - 1);
   }
   void bridge(const Side& bottom, const Side& top)
   {
      for (size_t i = 0; i < bottom.size(); i++)
      {
         size_t j = (i + 1) % bottom.size();
         mesh.faces.push_back({{bottom[i], bottom[j], top[j], top[i]}});
      }
   }
   // Four counterclockwise boundaries define a transfinite interpolation patch.
   void patch(Side bottom, Side right, Side top, Side left, bool flip)
   {
      std::reverse(top.begin(), top.end());
      std::reverse(left.begin(), left.end());
      auto prev = bottom;
      for (size_t y = 1; y < left.size(); y++)
      {
         const float v = float(y) / float(left.size() - 1);
         Side row{left[y]};
         for (size_t x = 1; x + 1 < bottom.size(); x++)
         {
            if (y + 1 == left.size())
            {
               row.push_back(top[x]);
               continue;
            }
            const float u = float(x) / float(bottom.size() - 1);
            const auto& p = mesh.positions;
            auto a = glm::mix(p[bottom[x]], p[top[x]], v);
            auto b = glm::mix(p[left[y]], p[right[y]], u);
            auto c = glm::mix(glm::mix(p[bottom.front()], p[bottom.back()], u), glm::mix(p[top.front()], p[top.back()], u), v);
            row.push_back(point(P(a + b - c), a.z));
         }
         row.push_back(right[y]);
         for (size_t i = 1; i < row.size(); i++)
         {
            PolygonFace f{{prev[i - 1], prev[i], row[i], row[i - 1]}};
            if (flip)
            {
               std::swap(f.corners[1], f.corners[3]);
            }
            mesh.faces.push_back(f);
         }
         prev = std::move(row);
      }
   }
};

P rotate(P p, int i)
{
   while (i-- > 0)
   {
      p = {-p.y, p.x};
   }
   return p;
}

// One central grid and four arm grids share the re-entrant corners.
Side crossCap(Builder& b, float span, float bar, float r, float z, bool flip, bool cap = true, int steps = 4, int arc = 6)
{
   const float w = bar / 2, h = span / 2;
   Side rim;
   Side centre[4];
   for (int arm = 0; arm < 4; arm++)
   {
      const auto add = [&](P p) { rim.push_back(b.point(rotate(p, arm), z)); };
      add({w, -w});
      for (int i = 1; i <= steps; i++)
      {
         add({std::lerp(w, h - r, float(i) / steps), -w});
      }
      if (r > 0)
      {
         for (int i = 1; i <= arc; i++)
         {
            float a = quarter * (float(i) / arc - 1);
            add({h - r + r * std::cos(a), -w + r + r * std::sin(a)});
         }
      }
      for (int i = 1; i <= steps; i++)
      {
         add({h, std::lerp(-w + r, w - r, float(i) / steps)});
      }
      if (r > 0)
      {
         for (int i = 1; i <= arc; i++)
         {
            float a = quarter * float(i) / arc;
            add({h - r + r * std::cos(a), w - r + r * std::sin(a)});
         }
      }
      for (int i = 1; i < steps; i++)
      {
         add({std::lerp(h - r, w, float(i) / steps), w});
      }
   }
   if (!cap)
   {
      return rim;
   }
   const int depth = steps + (r > 0 ? arc / 2 : 0), width = steps + (r > 0 ? arc : 0);
   for (int arm = 0; arm < 4; arm++)
   {
      auto slice = [&](int start, int count)
      {
         Side s;
         for (int i = 0; i <= count; i++)
         {
            s.push_back(rim[(arm * (2 * depth + width) + start + i) % rim.size()]);
         }
         return s;
      };
      auto& c = centre[arm];
      c.push_back(slice(0, 0)[0]);
      for (int i = 1; i < width; i++)
      {
         c.push_back(b.point(rotate({w, std::lerp(-w, w, float(i) / width)}, arm), z));
      }
      c.push_back(slice(2 * depth + width, 0)[0]);
      b.patch(slice(0, depth), slice(depth, width), slice(depth + width, depth), Side(c.rbegin(), c.rend()), flip);
   }
   b.patch(centre[0], centre[1], centre[2], centre[3], flip);
   return rim;
}

struct Contour
{
   std::vector<P> points;
   std::vector<P> offsets;
   std::array<size_t, 4> corners{};
};

Contour makeContour(const std::vector<glm::vec3>& points)
{
   Contour c;
   for (auto& piece : outlinecurve::pieces(points))
   {
      auto samples = outlinecurve::sample(piece, quarter / 12);
      for (size_t i = 0; i + 1 < samples.size(); i++)
      {
         if (c.points.empty() || glm::distance(c.points.back(), samples[i]) > 1e-4f)
         {
            c.points.push_back(samples[i]);
         }
      }
   }
   auto& p = c.points;
   if (p.size() < 4)
   {
      return {};
   }
   float area = 0;
   for (size_t i = 0; i < p.size(); i++)
   {
      auto q = p[(i + 1) % p.size()];
      area += p[i].x * q.y - p[i].y * q.x;
   }
   if (area < 0)
   {
      std::reverse(p.begin(), p.end());
   }
   for (int k = 0; k < 4; k++)
   {
      const P dir = rotate({-1, -1}, k);
      auto it = std::max_element(p.begin(), p.end(), [&](P a, P b) { return glm::dot(a, dir) < glm::dot(b, dir); });
      if (!k)
      {
         std::rotate(p.begin(), it, p.end());
      }
      else
      {
         c.corners[k] = it - p.begin();
      }
   }
   for (size_t i = 0; i < p.size(); i++)
   {
      auto a = glm::normalize(p[i] - p[(i + p.size() - 1) % p.size()]);
      auto b = glm::normalize(p[(i + 1) % p.size()] - p[i]);
      if (glm::dot(a, b) < -0.99f)
      {
         return {};
      }
      c.offsets.push_back(rotate(a + b, 1) / (1.f + glm::dot(a, b)));
   }
   return c;
}
}  // namespace

// Match the raised tips and smooth intersection on the D-pad. Use the
// same number of vertices on each inset so the rim is a continuous strip. A coarse pad (few quads to spend)
// takes one step along each arm, two around each corner and a single rounded step to the top.
PolygonMesh deckCross(bool coarse)
{
   Builder b;
   const int steps = coarse ? 1 : 2, arc = coarse ? 2 : 4;
   const auto insets = coarse ? std::vector<float>{0.f, 0.8f} : std::vector<float>{0.f, 0.1f, 0.4f, 0.8f};
   auto previous = crossCap(b, 22.1f, 8.7f, 0.9f, -4.6f, true, true, steps, arc);
   const auto start = b.mesh.positions.size();
   for (float inset : insets)
   {
      auto rim = crossCap(b, 22.1f - 2 * inset, 8.7f - 2 * inset, 0.9f - inset, 0, false, inset == insets.back(), steps, arc);
      b.bridge(previous, rim);
      previous = std::move(rim);
      float blend = std::sqrt(0.9f) - std::sqrt(inset);
      for (auto id : previous)
      {
         b.mesh.positions[id].z = -blend * blend;
      }
   }
   for (size_t i = start; i < b.mesh.positions.size(); ++i)
   {
      auto& p = b.mesh.positions[i];
      p.z += 2.497f - 0.752f * std::pow(std::max(0.f, 1 - glm::length(P(p)) / 10.2f), 1.35f);
   }
   return std::move(b.mesh);
}

namespace
{
/// \brief extra points along each straight side of a panel, so its quads come out about `edge` long; none for 0.
using Splits = std::array<int, 4>;

/// \brief the side of a ring from the middle point of corner `i` to that of the next corner, both included; `middles`
/// are the ring positions of the corners' middle points.
Side between(const Side& ring, const std::array<size_t, 4>& middles, int i)
{
   Side side;
   const auto end = middles[(i + 1) % 4];
   for (auto k = middles[i];; k = (k + 1) % ring.size())
   {
      side.push_back(ring[k]);
      if (k == end)
      {
         return side;
      }
   }
}

/// \brief closes a ring of four corners of five points, with their sides split by `splits`, with one quad grid.
void gridCap(Builder& b, const Side& ring, const Splits& splits, bool flip)
{
   std::array<size_t, 4> middles{2, 0, 0, 0};
   for (int i = 1; i < 4; i++)
   {
      middles[i] = middles[i - 1] + 5 + splits[i - 1];
   }
   b.patch(between(ring, middles, 2), between(ring, middles, 3), between(ring, middles, 0), between(ring, middles, 1), flip);
}

/// \brief the rim of a window: five points round each corner, matching the five points of a panel's rounded
/// corner, so the frame between them is one ring of quads, and the panel's splits along each side. The middle point is
/// the window's corner (the middle of its arc, when rounded); the others step back along its two sides by half and
/// all of `step`.
Side windowRing(Builder& b, const PanelWindow& window, float step, float z, const Splits& splits)
{
   const P corners[] = {window.max, {window.min.x, window.max.y}, window.min, {window.max.x, window.min.y}};
   Side ring;
   for (int i = 0; i < 4; i++)
   {
      const P back = rotate({0, -1}, i), ahead = rotate({-1, 0}, i);
      const P arc_middle = corners[i] + window.radius * (1 - std::numbers::sqrt2_v<float> / 2) * (back + ahead);
      for (const float t : {-1.f, -0.5f, 0.f, 0.5f, 1.f})
      {
         ring.push_back(b.point(t == 0 ? arc_middle : corners[i] + step * std::abs(t) * (t < 0 ? back : ahead), z));
      }
      const P from = corners[i] + step * ahead, to = corners[(i + 1) % 4] + step * rotate({0, -1}, (i + 1) % 4);
      for (int k = 1; k <= splits[i]; k++)
      {
         ring.push_back(b.point(glm::mix(from, to, static_cast<float>(k) / static_cast<float>(splits[i] + 1)), z));
      }
   }
   return ring;
}

// A single central quad, four strips and rounded corner patches. Capsules
// share the two centres on each end and omit the zero-length strips. A coarse panel (a small part, few
// segments) turns each corner in two steps and each bevel in one.
// With a window, the top is a ring of quads round the window instead, its walls go down to the window's floor,
// and a window through the whole panel leaves a ring on the bottom too.
// A panel with a window can split its straight sides into quads about `edge` long; a bevel under a quarter of that
// is left out, as it would only add slivers.
std::expected<PolygonMesh, std::string>
panel(P size, float radius, float bottom, float top, float bevel, bool coarse, const PanelWindow* window, float edge = 0)
{
   const int arc = coarse ? 2 : 4, bevel_steps = coarse ? 1 : 2;
   const P extent = size * 0.5f - radius;
   if (extent.x <= 0 || extent.y < 0 || bevel < 0 || bevel >= radius || top - bottom <= 2 * bevel)
   {
      return std::unexpected("Unsupported rounded panel dimensions");
   }
   Builder b;
   const P centres[] = {{extent.x, extent.y}, {-extent.x, extent.y}, {-extent.x, -extent.y}, {extent.x, -extent.y}};
   const bool capsule = extent.y == 0;
   Splits splits{};
   if (window && (edge > 0))
   {
      const float sides[] = {2 * extent.x, 2 * extent.y, 2 * extent.x, 2 * extent.y};
      for (int i = 0; i < 4; i++)
      {
         splits[i] = std::max(0, static_cast<int>(std::lround(sides[i] / edge)) - 1);
      }
      bevel = (bevel < edge / 4) ? 0.f : bevel;
   }
   Side window_top, window_bottom;
   if (window)
   {
      const P span = window->max - window->min;
      const float step = std::min(radius, 0.25f * std::min(span.x, span.y));
      if (coarse || capsule || span.x <= 0 || span.y <= 0 || window->floor >= top || window->floor < bottom || window->radius < 0 ||
          window->radius > step / 2)
      {
         return std::unexpected("Unsupported panel window");
      }
      window_top = windowRing(b, *window, step, top, splits);
      window_bottom = windowRing(b, *window, step, window->floor, splits);
   }
   const bool through = window && (window->floor == bottom);
   Side previous;
   auto layer = [&](float r, float z, bool cap, bool flip)
   {
      Side row;
      Id arcs[4][5]{};
      for (int i = 0; i < 4; i++)
      {
         for (int j = 0; j <= arc; j++)
         {
            if (capsule && j == arc && i % 2 == 1)
            {
               continue;
            }
            const float a = quarter * (i + static_cast<float>(j) / arc);
            arcs[i][j] = b.point(centres[i] + r * P(std::cos(a), std::sin(a)), z);
            row.push_back(arcs[i][j]);
         }
         const float side = quarter * static_cast<float>(i + 1);
         for (int k = 1; k <= splits[i]; k++)
         {
            const P along = glm::mix(centres[i], centres[(i + 1) % 4], static_cast<float>(k) / static_cast<float>(splits[i] + 1));
            row.push_back(b.point(along + r * P(std::cos(side), std::sin(side)), z));
         }
      }
      if (!previous.empty())
      {
         b.bridge(previous, row);
      }
      previous = row;
      if (!cap)
      {
         return;
      }
      if (window && !flip)
      {
         b.bridge(row, window_top);
         return;
      }
      if (through && flip)
      {
         b.bridge(window_bottom, row);
         return;
      }
      if (window && flip)
      {
         gridCap(b, row, splits, true);
         return;
      }
      auto face = [&](Id a, Id x, Id y, Id d)
      {
         if (flip)
         {
            std::swap(x, d);
         }
         b.mesh.faces.push_back({{a, x, y, d}});
      };
      Id c[4];
      for (int i = 0; i < 4; i++)
      {
         c[i] = capsule && i >= 2 ? c[3 - i] : b.point(centres[i], z);
      }
      if (!capsule)
      {
         face(c[0], c[1], c[2], c[3]);
      }
      for (int i = 0; i < 4; i++)
      {
         int next = (i + 1) % 4;
         if (c[i] == c[next])
         {
            arcs[i][arc] = arcs[next][0];
         }
         else
         {
            face(c[i], arcs[i][arc], arcs[next][0], c[next]);
         }
         for (int j = 0; j < arc; j += 2)
         {
            face(c[i], arcs[i][j], arcs[i][j + 1], arcs[i][j + 2]);
         }
      }
   };
   if (bevel == 0)
   {
      layer(radius, bottom, true, true);
      layer(radius, top, true, false);
   }
   else
   {
      for (int i = 0; i <= bevel_steps; ++i)
      {
         const float a = quarter * static_cast<float>(i) / bevel_steps;
         layer(radius - bevel + bevel * std::sin(a), bottom + bevel * (1 - std::cos(a)), i == 0, true);
      }
      for (int i = 0; i <= bevel_steps; ++i)
      {
         const float a = quarter * static_cast<float>(i) / bevel_steps;
         layer(radius - bevel + bevel * std::cos(a), top - bevel + bevel * std::sin(a), i == bevel_steps, false);
      }
   }
   if (window)
   {
      b.bridge(window_top, window_bottom);
      if (!through)
      {
         gridCap(b, window_bottom, splits, false);
      }
   }
   return std::move(b.mesh);
}
}  // namespace

std::expected<PolygonMesh, std::string> roundedPanel(P size, float radius, float bottom, float top, float bevel, bool coarse)
{
   return panel(size, radius, bottom, top, bevel, coarse, nullptr);
}

std::expected<PolygonMesh, std::string>
windowedPanel(P size, float radius, float bottom, float top, float bevel, const PanelWindow& window, float edge)
{
   return panel(size, radius, bottom, top, bevel, false, &window, edge);
}

bool hasBevel(const NodeInstance& extrude)
{
   return (extrude.values.size() > 4) && (extrude.values[4].x > 0.0f);
}

std::expected<PolygonMesh, std::string> extrudeMesh(const SceneObject& o)
{
   if (o.modifiers.size() != 1 || o.modifiers[0].type_id != "extrude" || !o.modifiers[0].enabled)
   {
      return std::unexpected("Expected one extrusion");
   }
   const auto& args = o.modifiers[0].values;
   if (args.size() < 4 || args[0].x <= 0 || args[2].x != 0 || hasBevel(o.modifiers[0]))
   {
      return std::unexpected("Expected a positive extrusion without taper or bevel");
   }
   const float h = args[0].x, r = std::min(args[1].x, h / 2), z = args[3].x ? -h / 2 : 0.f;
   Builder b;
   const auto& values = o.shape.values;
   if (o.shape.type_id == "cross" && values.size() >= 3)
   {
      const float span = values[0].x, bar = values[1].x, corner = values[2].x;
      if (r != 0 || corner < 0 || std::min(span - bar, bar) <= 2 * corner)
      {
         return std::unexpected("Unsupported cross dimensions");
      }
      auto bottom = crossCap(b, span, bar, corner, z, true);
      auto top = crossCap(b, span, bar, corner, z + h, false);
      b.bridge(bottom, top);
   }
   else
   {
      Contour c;
      if (o.shape.type_id == "outline")
      {
         c = makeContour(o.shape.points);
      }
      else if (o.shape.type_id == "rectangle" && values.size() >= 2)
      {
         const P a = P(values[0]) * 0.5f;
         const float k = values[1].x;
         c = makeContour({{-a.x, -a.y, k}, {a.x, -a.y, k}, {a.x, a.y, k}, {-a.x, a.y, k}});
      }
      else
      {
         return std::unexpected("Unsupported profile");
      }
      const auto& p = c.points;
      const auto& k = c.corners;
      if (p.empty() || !k[1] || k[1] >= k[2] || p.size() % 2 != 0 || k[2] != p.size() / 2 || k[3] != k[1] + k[2])
      {
         return std::unexpected("Profile needs matching opposite sides");
      }
      Side last;
      auto ring = [&](float inset, float height, bool cap, bool flip)
      {
         Side row;
         for (size_t i = 0; i < p.size(); i++)
         {
            row.push_back(b.point(p[i] + inset * c.offsets[i], height));
         }
         if (!last.empty())
         {
            b.bridge(last, row);
         }
         if (cap)
         {
            auto side = [&](int j)
            {
               Side s;
               for (size_t i = k[j]; i <= (j == 3 ? p.size() : k[j + 1]); i++)
               {
                  s.push_back(row[i % p.size()]);
               }
               return s;
            };
            b.patch(side(0), side(1), side(2), side(3), flip);
         }
         last = std::move(row);
      };
      ring(r, z, true, true);
      if (r > 0)
      {
         for (int i = 1; i <= 6; i++)
         {
            float a = quarter * i / 6;
            ring(r * (1 - std::sin(a)), z + r * (1 - std::cos(a)), false, false);
         }
      }
      if (h > 2 * r)
      {
         ring(0, z + h - r, r == 0, false);
      }
      if (r > 0)
      {
         for (int i = 1; i <= 6; i++)
         {
            float a = quarter * i / 6;
            ring(r * (1 - std::cos(a)), z + h - r + r * std::sin(a), i == 6, false);
         }
      }
   }
   // Closed edge incidence alone cannot detect an inverted cap patch.
   for (const auto& face : b.mesh.faces)
   {
      const auto& v = face.corners;
      const auto& p = b.mesh.positions;
      const auto n = glm::cross(p[v[2]] - p[v[0]], p[v[3]] - p[v[1]]);
      for (int i = 0; i < 4; i++)
      {
         const auto a = p[v[(i + 1) % 4]] - p[v[i]];
         const auto d = p[v[(i + 3) % 4]] - p[v[i]];
         if (!(glm::dot(glm::cross(a, d), n) > 0))
         {
            return std::unexpected("Folded or degenerate extrusion patch");
         }
      }
   }
   const auto triangles = b.mesh.triangulate();
   if (!triangles.isWatertight() || !(triangles.volume() > 0))
   {
      return std::unexpected("Invalid extrusion");
   }
   return std::move(b.mesh);
}
