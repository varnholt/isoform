#include "core/wingnutmesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace
{
constexpr float quarter = 0.5f * std::numbers::pi_v<float>;

/// \brief a line along the wing: how far inside the wing's outline it runs, and its place across the thickness.
struct RimLine
{
   float inset;
   float y;
};

/// \brief one wing, seen from the side in x and z. Its middle follows a quarter circle out of the hub.
struct Wing
{
   explicit Wing(const MetricSize& size)
       : hub_radius(0.5f * size.wing_hub),
         root_width(0.28f * size.wing_base),
         tip(0.27f * size.wing_height),
         bend(size.wing_height - tip - 0.42f * size.wing_base),
         centre(0.5f * size.wing_span - tip - bend, 0.42f * size.wing_base + bend)
   {
      const float thickness = 0.22f * hub_radius;
      const float rounding = 0.7f * thickness;
      const float half = rounding * std::numbers::sqrt2_v<float> / 2.f;
      rim = {
         {{rounding, -thickness},
          {rounding - half, rounding - thickness - half},
          {0.f, rounding - thickness},
          {0.f, thickness - rounding},
          {rounding - half, thickness - rounding + half},
          {rounding, thickness}}
      };
   }

   /// \param along angle on the quarter circle, from 0 in the hub to a quarter turn at the tip
   /// \param across -1 on the outer, lower side to 1 on the inner, upper side
   glm::vec3 point(float along, float across, const RimLine& line) const
   {
      const float width = glm::mix(root_width, tip, glm::smoothstep(0.35f, 1.f, along / quarter));
      const float radius = bend - across * (width - line.inset);
      return {centre.x + radius * std::sin(along), line.y, centre.y - radius * std::cos(along)};
   }

   /// \brief returns the angle at which a line leaves the hub.
   float root(float across, const RimLine& line) const
   {
      const float wall = std::sqrt(hub_radius * hub_radius - line.y * line.y);
      float inside = 0.f;
      float outside = quarter;
      for (int i = 0; i < 30; ++i)
      {
         const float middle = 0.5f * (inside + outside);
         ((point(middle, across, line).x < wall) ? inside : outside) = middle;
      }
      return outside;
   }

   float hub_radius;
   float root_width;
   float tip;
   float bend;
   glm::vec2 centre;
   std::array<RimLine, 6> rim;  //!< around the rounded edge, from one side of the wing to the other
};

constexpr int rim_lines = 6;

/// \brief the vertices where a wing meets the hub: rows from its lower to its upper edge, one column per rim line. Only the
/// first and last row have vertices between the outer columns.
using Root = std::vector<std::array<uint32_t, rim_lines>>;

/// \brief adds one wing.
/// \param rows quads across the wing; even
/// \param turn 1 for the wing towards +x, -1 for the one towards -x
Root addWing(PartBuilder& builder, const Wing& wing, int rows, float turn)
{
   const int stations = rows + 2;
   const int side = rows / 2;
   const int arc = rows + 2 * side;
   const int last = 2 * stations + arc;
   const auto add = [&](glm::vec3 p) { return builder.add({turn * p.x, turn * p.y, p.z}); };
   const auto across = [&](int row) { return 2.f * static_cast<float>(row) / static_cast<float>(rows) - 1.f; };
   const auto at_station = [&](int station, float v, const RimLine& line)
   { return wing.point(glm::mix(wing.root(v, line), quarter, static_cast<float>(station) / static_cast<float>(stations)), v, line); };

   // the outlines: out along the lower side, round the tip and back along the upper side
   std::array<Ring, rim_lines> outline;
   for (size_t j = 0; j < outline.size(); ++j)
   {
      const auto& line = wing.rim[j];
      for (int i = 0; i <= last; ++i)
      {
         if (i <= stations)
         {
            outline[j].push_back(add(at_station(i, -1.f, line)));
         }
         else if (i >= last - stations)
         {
            outline[j].push_back(add(at_station(last - i, 1.f, line)));
         }
         else
         {
            const float angle = 2.f * quarter * static_cast<float>(i - stations) / static_cast<float>(arc);
            const float radius = wing.tip - line.inset;
            outline[j].push_back(
               add({wing.centre.x + wing.bend + radius * std::cos(angle), line.y, wing.centre.y + radius * std::sin(angle)})
            );
         }
      }
   }
   for (size_t j = 0; j + 1 < outline.size(); ++j)
   {
      for (size_t i = 0; i + 1 < outline[j].size(); ++i)
      {
         builder.face(outline[j][i], outline[j + 1][i], outline[j + 1][i + 1], outline[j][i + 1], false);
      }
   }

   Root root(static_cast<size_t>(rows + 1));
   for (size_t j = 0; j < outline.size(); ++j)
   {
      root.front()[j] = outline[j].front();
      root.back()[j] = outline[j].back();
   }
   for (const size_t j : {size_t{0}, outline.size() - 1})
   {
      const auto& line = wing.rim[j];
      const auto& edge = outline[j];
      const auto edge_at = [&](int i) { return edge[static_cast<size_t>(i)]; };
      const auto edge_point = [&](int i)
      {
         const float angle = 2.f * quarter * static_cast<float>(i) / static_cast<float>(arc);
         return (wing.tip - line.inset) * glm::vec2(std::cos(angle), std::sin(angle));
      };
      std::vector<Ring> grid;
      for (int station = 0; station <= stations + side; ++station)
      {
         auto& row = grid.emplace_back();
         const int up = station - stations;
         for (int k = 0; k <= rows; ++k)
         {
            if (k == 0)
            {
               row.push_back(edge_at(station));
            }
            else if (k == rows)
            {
               row.push_back(edge_at(last - station));
            }
            else if (up == side)
            {
               row.push_back(edge_at(station + k));
            }
            else if (up <= 0)
            {
               row.push_back(add(at_station(station, across(k), line)));
            }
            else
            {
               // the half disc of the tip, between its diameter, both flanks and the top
               const float u = static_cast<float>(k) / static_cast<float>(rows);
               const float v = static_cast<float>(up) / static_cast<float>(side);
               const auto diameter = glm::vec2(-across(k) * (wing.tip - line.inset), 0.f);
               const auto flanks = glm::mix(edge_point(up), edge_point(arc - up), u);
               const auto ends = glm::mix(diameter, edge_point(side + k), v);
               const auto corners =
                  glm::mix(glm::mix(edge_point(0), edge_point(arc), u), glm::mix(edge_point(side), edge_point(arc - side), u), v);
               const auto p = flanks + ends - corners;
               row.push_back(add({wing.centre.x + wing.bend + p.x, line.y, wing.centre.y + p.y}));
            }
         }
      }
      for (size_t a = 0; a + 1 < grid.size(); ++a)
      {
         for (size_t k = 0; k + 1 < grid[a].size(); ++k)
         {
            builder.face(grid[a][k], grid[a][k + 1], grid[a + 1][k + 1], grid[a + 1][k], j == 0);
         }
      }
      for (size_t k = 0; k < root.size(); ++k)
      {
         root[k][j] = grid.front()[k];
      }
   }
   return root;
}
}  // namespace

void addWingedHub(PartBuilder& builder, const MetricSize& size)
{
   const Wing wing(size);
   const int segments = builder.segments();
   const int half = segments / 2;
   const int rows = 2 * std::max(3, segments / 16);
   const float radius = wing.hub_radius;
   const float height = size.wing_base;
   const float edge = 0.06f * height;

   // The first six vertices of each half ring are the columns of a wing, the others share the rest of the half. The
   // rings start two vertices before the x axis, so they are not turned against the round rings below and above.
   constexpr int before = 2;
   const float wing_end = std::asin(wing.rim.back().y / radius);
   const auto column = [&](int i) { return (i + before) % half; };
   const auto angle = [&](int i)
   {
      const int c = column(i);
      const float within =
         (c < rim_lines)
            ? std::asin(wing.rim[static_cast<size_t>(c)].y / radius)
            : glm::mix(
                 wing_end, 2.f * quarter - wing_end, static_cast<float>(c - rim_lines + 1) / static_cast<float>(half - rim_lines + 1)
              );
      return within + 2.f * quarter * static_cast<float>((i + before) / half);
   };
   const auto ring = [&](float r, float z)
   { return builder.placedRing([&](int i) { return glm::vec3(r * std::cos(angle(i)), r * std::sin(angle(i)), z); }); };

   builder.to(ring(radius - edge, 0.f));
   builder.to(ring(radius, edge));

   const std::array<Root, 2> roots{addWing(builder, wing, rows, 1.f), addWing(builder, wing, rows, -1.f)};
   const auto& side = wing.rim.back();
   std::vector<Ring> wall;
   for (int row = 0; row <= rows; ++row)
   {
      auto& vertices = wall.emplace_back();
      const float share = static_cast<float>(row) / static_cast<float>(rows);
      const float across = 2.f * share - 1.f;
      const float at_wing = wing.point(wing.root(across, side), across, side).z;
      const float between = glm::mix(0.2f, 0.8f, share) * height;
      for (int i = 0; i < segments; ++i)
      {
         const int c = column(i);
         const auto which = static_cast<size_t>(((i + before) / half) % 2);
         if (c < rim_lines)
         {
            vertices.push_back(roots[which][static_cast<size_t>(row)][static_cast<size_t>(c)]);  // unused inside the wing
            continue;
         }
         const float away = static_cast<float>(std::min(c - rim_lines + 1, half - c)) / static_cast<float>(half - rim_lines + 1);
         const float z = glm::mix(at_wing, between, glm::smoothstep(0.f, 0.5f, away));
         vertices.push_back(builder.add({radius * std::cos(angle(i)), radius * std::sin(angle(i)), z}));
      }
   }
   builder.to(wall.front());
   for (size_t row = 0; row + 1 < wall.size(); ++row)
   {
      for (int i = 0; i < segments; ++i)
      {
         if (column(i) + 1 >= rim_lines)
         {
            const auto a = static_cast<size_t>(i);
            const auto b = static_cast<size_t>((i + 1) % segments);
            builder.face(wall[row][a], wall[row][b], wall[row + 1][b], wall[row + 1][a], false);
         }
      }
   }
   builder.start(wall.back());
   builder.to(ring(radius, height - edge));
   builder.to(ring(radius - edge, height));
}
