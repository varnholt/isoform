#include "core/fastenermesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>
#include <map>
#include <numbers>
#include <utility>
#include <vector>

#include "core/metricsizes.h"

namespace
{
using Ring = std::vector<uint32_t>;
constexpr float tau = 2.f * std::numbers::pi_v<float>;
constexpr int rows_per_turn = 4;  // foot, crest, crest, foot of the ridge

float minorOffset(float pitch)
{
   return 0.5412659f * pitch;
}

/// \brief returns the radius of a hexagon at an angle; its corners lie at multiples of 60 degrees.
float hexagonRadius(float flats, float angle)
{
   const float sixth = tau / 6.f;
   const float within = angle - sixth * std::floor(angle / sixth);
   return 0.5f * flats / std::cos(within - 0.5f * sixth);
}

struct Thread
{
   float base;
   float ridge;
   float pitch;
   float start;
   int turns;
};

/// \brief puts a part together along its profile, from ring to ring: up the outside, inwards over the top and down an
/// inside wall. Every ring has the same number of vertices, so all faces are quads.
class PartBuilder
{
public:
   explicit PartBuilder(int segments) : _segments(segments)
   {
   }

   /// \brief adds a ring; radius and height are functions of the angle.
   template <typename Radius, typename Height>
   Ring shapedRing(Radius radius, Height height)
   {
      Ring ring;
      for (int i = 0; i < _segments; ++i)
      {
         const float angle = tau * static_cast<float>(i) / static_cast<float>(_segments);
         ring.push_back(vertex(radius(angle), angle, height(angle)));
      }
      return ring;
   }

   Ring ring(float radius, float z)
   {
      return shapedRing([radius](float) { return radius; }, [z](float) { return z; });
   }

   Ring hexagon(float flats, float z)
   {
      return shapedRing([flats](float angle) { return hexagonRadius(flats, angle); }, [z](float) { return z; });
   }

   /// \brief the rim where a hexagon's sides meet a 30 degree chamfer cone that starts at `radius` on the height z;
   /// side is +1 for a top and -1 for a bottom.
   Ring chamferedHexagon(float flats, float radius, float z, float side)
   {
      const auto outline = [flats](float angle) { return hexagonRadius(flats, angle); };
      return shapedRing(outline, [&](float angle) { return z - side * (outline(angle) - radius) * std::numbers::inv_sqrt3_v<float>; });
   }

   void start(const Ring& ring)
   {
      _last = ring;
   }

   void to(const Ring& ring)
   {
      bridge(_last, ring);
      _last = ring;
   }

   const Ring& last() const
   {
      return _last;
   }

   float radius(const Ring& ring) const
   {
      return glm::length(glm::vec2(_mesh.positions[ring.front()]));
   }

   /// \brief closes a ring with three patches of a hexagon that meet in the middle.
   void cap(const Ring& rim, bool bottom)
   {
      const int side = _segments / 6;
      const auto count = static_cast<float>(side);
      const float z = _mesh.positions[rim.front()].z;
      std::map<std::pair<int, int>, uint32_t> spokes;  // vertices two patches share: (spoke, distance from the middle)
      const auto middle = vertex(0.f, 0.f, z);
      for (int patch = 0; patch < 3; ++patch)
      {
         std::vector<uint32_t> grid(static_cast<size_t>((side + 1) * (side + 1)));
         const auto at = [&](int a, int b) -> uint32_t& { return grid[static_cast<size_t>(b * (side + 1) + a)]; };
         const auto spoke = [&](int number, int distance)
         {
            const auto key = std::make_pair(number % 3, distance);
            const auto found = spokes.find(key);
            if (found != spokes.end())
            {
               return found->second;
            }
            const auto corner = _mesh.positions[rim[static_cast<size_t>(key.first * 2 * side)]];
            const auto index = add(glm::mix(glm::vec3(0, 0, z), corner, static_cast<float>(distance) / count));
            spokes.emplace(key, index);
            return index;
         };
         const int first = 2 * patch * side;
         for (int b = 0; b <= side; ++b)
         {
            for (int a = 0; a <= side; ++a)
            {
               if ((a == 0) && (b == 0))
               {
                  at(a, b) = middle;
               }
               else if (a == side)
               {
                  at(a, b) = rim[static_cast<size_t>((first + b) % _segments)];
               }
               else if (b == side)
               {
                  at(a, b) = rim[static_cast<size_t>((first + 2 * side - a) % _segments)];
               }
               else if (b == 0)
               {
                  at(a, b) = spoke(patch, a);
               }
               else if (a == 0)
               {
                  at(a, b) = spoke(patch + 1, b);
               }
               else
               {
                  // how far out, and where along the rim, both as on a regular hexagon
                  const auto reach = static_cast<float>(std::max(a, b));
                  const float along = (a >= b) ? static_cast<float>(b) / reach : 2.f - static_cast<float>(a) / reach;
                  const float position = static_cast<float>(first) + along * count;
                  const auto from = static_cast<size_t>(position);
                  const auto rim_point = glm::mix(
                     _mesh.positions[rim[from % rim.size()]], _mesh.positions[rim[(from + 1) % rim.size()]], position - std::floor(position)
                  );
                  at(a, b) = add(glm::mix(glm::vec3(0, 0, z), rim_point, reach / count));
               }
            }
         }
         for (int b = 0; b < side; ++b)
         {
            for (int a = 0; a < side; ++a)
            {
               face(at(a, b), at(a + 1, b), at(a + 1, b + 1), at(a, b + 1), bottom);
            }
         }
      }
   }

   /// \brief closes a round rim: a ring half way between a circle and a hexagon first, so the quads at the corners of the
   /// patches keep an open angle.
   void roundCap(const Ring& rim, float radius, bool bottom)
   {
      const float z = _mesh.positions[rim.front()].z;
      const float corner = 0.8f * radius;
      const float flats = corner * std::numbers::sqrt3_v<float>;
      const auto inner = shapedRing([&](float angle) { return 0.5f * (corner + hexagonRadius(flats, angle)); }, [z](float) { return z; });
      cap(inner, bottom);
      if (bottom)
      {
         bridge(inner, rim);
      }
      else
      {
         bridge(rim, inner);
      }
   }

   /// \brief closes a ring of a ball around (0, 0, middle) with a cap that follows the ball.
   void domeCap(const Ring& rim, float radius, float middle)
   {
      const auto first = _mesh.positions.size();
      roundCap(rim, this->radius(rim), false);
      for (auto i = first; i < _mesh.positions.size(); ++i)
      {
         auto& position = _mesh.positions[i];
         position.z = middle + std::sqrt(radius * radius - glm::dot(glm::vec2(position), glm::vec2(position)));
      }
   }

   /// \brief adds a thread. The strips wind up as a helix, so each end is a loop with a step of one turn: its four step
   /// edges make up for the four vertices a turn of the helix has less than a ring.
   /// \param inside true in a bore, where the profile runs from the top down
   void thread(const Thread& thread, bool inside)
   {
      constexpr std::array<float, rows_per_turn> heights{0.125f, 0.4375f, 0.5625f, 0.875f};
      const int columns = _segments - rows_per_turn;
      const int rows = rows_per_turn * thread.turns;
      std::vector<uint32_t> grid;
      for (int row = 0; row < rows; ++row)
      {
         const auto turn = static_cast<float>(row / rows_per_turn);
         const int part = row % rows_per_turn;
         for (int column = 0; column < columns; ++column)
         {
            // half a ring step after the rings' first vertex, so no corner of the step runs straight on into a ring
            const float around = static_cast<float>(column) / static_cast<float>(columns) + 0.5f / static_cast<float>(_segments);
            const float along = turn + around;
            const bool crest = (part == 1) || (part == 2);
            const float fade =
               crest ? glm::smoothstep(0.f, 0.4f, along) * glm::smoothstep(0.f, 0.4f, static_cast<float>(thread.turns) - along) : 0.f;
            const float height = thread.start + thread.pitch * (along + heights[static_cast<size_t>(part)]);
            grid.push_back(vertex(glm::mix(thread.base, thread.ridge, fade), tau * around, height));
         }
      }
      const auto at = [&](int column, int row) { return grid[static_cast<size_t>(row * columns + column)]; };
      for (int row = 0; row + 1 < rows; ++row)
      {
         for (int column = 0; column + 1 < columns; ++column)
         {
            face(at(column, row), at(column + 1, row), at(column + 1, row + 1), at(column, row + 1), inside);
         }
         if (row + rows_per_turn + 1 < rows)
         {
            face(at(columns - 1, row), at(0, row + rows_per_turn), at(0, row + rows_per_turn + 1), at(columns - 1, row + 1), inside);
         }
      }
      Ring lower;
      Ring upper;
      for (int column = 0; column < columns; ++column)
      {
         lower.push_back(at(column, 0));
         upper.push_back(at(column, rows - 1));
      }
      for (int step = 0; step < rows_per_turn; ++step)
      {
         lower.push_back(at(0, rows_per_turn - step));
         upper.push_back(at(columns - 1, rows - 2 - step));
      }
      // The open side of the step is left of the seam at the lower end and right of it at the upper end, so the ring
      // vertices that join the step edges lie on that side.
      const Ring upper_end = turned(upper, -rows_per_turn - 1);
      bridge(_last, inside ? upper_end : lower);
      _last = inside ? lower : upper_end;
   }

   PolygonMesh take()
   {
      return std::move(_mesh);
   }

private:
   uint32_t add(glm::vec3 position)
   {
      _mesh.positions.push_back(position);
      return static_cast<uint32_t>(_mesh.positions.size() - 1);
   }

   uint32_t vertex(float radius, float angle, float z)
   {
      return add({radius * std::cos(angle), radius * std::sin(angle), z});
   }

   void face(uint32_t a, uint32_t b, uint32_t c, uint32_t d, bool flipped)
   {
      _mesh.faces.push_back(flipped ? PolygonFace{{a, d, c, b}} : PolygonFace{{a, b, c, d}});
   }

   static Ring turned(const Ring& ring, int by)
   {
      Ring result(ring.size());
      const auto count = static_cast<int>(ring.size());
      for (int i = 0; i < count; ++i)
      {
         result[static_cast<size_t>(i)] = ring[static_cast<size_t>((i + by + count) % count)];
      }
      return result;
   }

   void bridge(const Ring& from, const Ring& next)
   {
      for (size_t i = 0; i < from.size(); ++i)
      {
         const size_t j = (i + 1) % from.size();
         face(from[i], from[j], next[j], next[i], false);
      }
   }

   int _segments;
   PolygonMesh _mesh;
   Ring _last;
};

/// \brief the values of a part's parameters in the order of its node file.
struct ScrewValues
{
   const MetricSize& size;
   float length;
   bool threaded;
   float thread_length;
   float clearance;
};

enum class ShaftTop
{
   Head,   //!< a head follows
   Open,   //!< no head: the thread is centred between the ends
   Closed  //!< no head, and the top is closed with the same chamfer as the tip
};

/// \brief builds the shaft from the tip up to `top`, as metricShaft() and metricHeadless() in shaders/fasteners.glsl.
void addShaft(PartBuilder& builder, const ScrewValues& screw, float top, float tip, ShaftTop end_kind = ShaftTop::Head)
{
   const float pitch = screw.size.pitch;
   const float major = 0.5f * screw.size.diameter - screw.clearance;
   const float minor = major - minorOffset(pitch);
   const float span = top - tip;
   const float cut = (screw.thread_length > 0.f) ? std::min(screw.thread_length, span) : span;
   const int turns = static_cast<int>(std::floor(cut / pitch - 2.1f));
   const bool threaded = screw.threaded && (turns >= 2);
   const float chamfer = threaded ? 0.5f * pitch : std::min(0.6f * pitch, 0.5f * span);
   const float radius = threaded ? minor : major;
   const auto end = builder.ring(radius - chamfer, tip);
   builder.roundCap(end, radius - chamfer, true);
   builder.start(end);
   builder.to(builder.ring(radius, tip + chamfer));
   if (threaded)
   {
      const bool centred = end_kind != ShaftTop::Head;
      const float start = centred ? 0.5f * (top + tip - pitch * static_cast<float>(turns + 1)) : tip + chamfer;
      builder.thread({minor, major, pitch, start, turns}, false);
      builder.to(builder.ring(minor, start + pitch * static_cast<float>(turns + 1)));
      if (cut < span)
      {
         builder.to(builder.ring(minor, tip + cut - (major - minor)));
         builder.to(builder.ring(major, tip + cut));
      }
   }
   const float upper = (!threaded || (cut < span)) ? major : minor;
   builder.to(builder.ring(upper, (end_kind == ShaftTop::Closed) ? top - chamfer : top));
   if (end_kind == ShaftTop::Closed)
   {
      builder.to(builder.ring(upper - chamfer, top));
      builder.roundCap(builder.last(), upper - chamfer, false);
   }
}

void addSocket(PartBuilder& builder, float flats, float top, float depth)
{
   const float entry = 0.08f * flats;
   builder.to(builder.hexagon(flats + 2.f * entry, top));
   builder.to(builder.hexagon(flats, top - entry));
   builder.to(builder.hexagon(flats, top - depth));
   builder.cap(builder.last(), false);
}

void addSocketHead(PartBuilder& builder, const MetricSize& size)
{
   const float radius = 0.5f * size.socket_head;
   const float edge = 0.08f * size.diameter;
   const float half = edge * (1.f - std::numbers::sqrt2_v<float> / 2.f);
   for (const auto& [inset, z] :
        {std::pair{edge, 0.f}, {half, half}, {0.f, edge}, {0.f, size.diameter - edge}, {half, size.diameter - half}, {edge, size.diameter}})
   {
      builder.to(builder.ring(radius - inset, z));
   }
   addSocket(builder, size.socket_key, size.diameter, size.socket_depth);
}

void addHexHead(PartBuilder& builder, const MetricSize& size)
{
   const float rim = 0.475f * size.across_flats;
   const float face = 0.05f * size.diameter;
   builder.to(builder.ring(rim, 0.f));
   builder.to(builder.ring(rim, face));
   builder.to(builder.hexagon(size.across_flats, face));
   builder.to(builder.chamferedHexagon(size.across_flats, rim, size.hex_head_height, 1.f));
   builder.to(builder.ring(rim, size.hex_head_height));
   builder.roundCap(builder.last(), rim, false);
}

void addButtonHead(PartBuilder& builder, const MetricSize& size)
{
   const float radius = 0.5f * size.button_head;
   const float height = size.button_height;
   const float edge = 0.1f * height;
   const float flat_top = 0.72f * size.button_key;
   const float middle = 0.5f * (flat_top * flat_top + height * height - radius * radius - edge * edge) / (height - edge);
   const float ball = glm::length(glm::vec2(radius, edge - middle));
   builder.to(builder.ring(radius, 0.f));
   const float first = std::atan2(edge - middle, radius);
   const float last = std::atan2(height - middle, flat_top);
   constexpr int steps = 5;
   for (int i = 0; i <= steps; ++i)
   {
      const float angle = glm::mix(first, last, static_cast<float>(i) / static_cast<float>(steps));
      builder.to(builder.ring(ball * std::cos(angle), middle + ball * std::sin(angle)));
   }
   addSocket(builder, size.button_key, height, size.button_depth);
}

/// \brief the values of a nut's parameters in the order of its node file.
struct NutValues
{
   const MetricSize& size;
   bool threaded;
   float clearance;

   float major() const
   {
      return 0.5f * size.diameter + clearance;
   }
};

/// \brief a thread that is centred in a bore of a given height, as metricBore() in shaders/fasteners.glsl.
struct Bore
{
   Bore(const NutValues& nut, float height)
       : turns(static_cast<int>(std::floor(height / nut.size.pitch - 1.2f))),
         margin(0.5f * (height - static_cast<float>(turns + 1) * nut.size.pitch))
   {
   }

   int turns;
   float margin;  //!< free room at both ends, also the size of the chamfers
};

/// \brief runs down the bore to the ring at its mouth in z = 0.
void addBore(PartBuilder& builder, const NutValues& nut, const Bore& bore, const Ring& mouth)
{
   const float major = nut.major();
   if (nut.threaded)
   {
      builder.thread({major, major - minorOffset(nut.size.pitch), nut.size.pitch, bore.margin, bore.turns}, true);
   }
   builder.to(builder.ring(major, bore.margin));
   builder.to(mouth);
}

PolygonMesh lockNutMesh(const NutValues& nut, int segments)
{
   PartBuilder builder(segments);
   const float flats = nut.size.lock_flats;
   const float height = nut.size.lock_height;
   const float hexagon = height * 2.f / 3.f;
   const float major = nut.major();
   const Bore bore(nut, hexagon);
   const float rim = 0.475f * flats;
   const float collar = 0.44f * flats;
   const float lip = 1.1f * major;
   const float edge = 0.5f * (collar - lip);
   const float half = edge * (1.f - std::numbers::sqrt2_v<float> / 2.f);
   const float insert = 0.94f * major;
   const float insert_top = 0.92f * height;
   const auto mouth = builder.ring(major + bore.margin, 0.f);
   builder.start(mouth);
   builder.to(builder.ring(rim, 0.f));
   builder.to(builder.chamferedHexagon(flats, rim, 0.f, -1.f));
   builder.to(builder.chamferedHexagon(flats, rim, hexagon, 1.f));
   for (const auto& [radius, z] :
        {std::pair{rim, hexagon},
         {collar, hexagon},
         {collar, height - edge},
         {collar - half, height - half},
         {collar - edge, height},
         {lip, height},
         {lip, insert_top},
         {insert, insert_top},
         {insert, hexagon},
         {major + bore.margin, hexagon},
         {major, hexagon - bore.margin}})
   {
      builder.to(builder.ring(radius, z));
   }
   addBore(builder, nut, bore, mouth);
   return builder.take();
}

PolygonMesh flangeNutMesh(const NutValues& nut, int segments)
{
   PartBuilder builder(segments);
   const float flats = nut.size.flange_flats;
   const float height = nut.size.flange_height;
   const float radius = 0.5f * nut.size.flange_diameter;
   const float rim = 0.475f * flats;
   const Bore bore(nut, height);
   const auto mouth = builder.ring(nut.major() + bore.margin, 0.f);
   const auto outline = [flats](float angle) { return hexagonRadius(flats, angle); };
   builder.start(mouth);
   builder.to(builder.ring(radius, 0.f));
   builder.to(builder.ring(radius, nut.size.flange_edge));
   builder.to(builder.shapedRing(outline, [&](float angle) { return nut.size.flange_edge + 0.4f * (radius - outline(angle)); }));
   builder.to(builder.chamferedHexagon(flats, rim, height, 1.f));
   builder.to(builder.ring(rim, height));
   builder.to(builder.ring(nut.major() + bore.margin, height));
   builder.to(builder.ring(nut.major(), height - bore.margin));
   addBore(builder, nut, bore, mouth);
   return builder.take();
}

/// \brief the only nut whose bore ends inside: it starts at the closed end, runs down the bore and up the outside.
PolygonMesh capNutMesh(const NutValues& nut, int segments)
{
   PartBuilder builder(segments);
   const float flats = nut.size.across_flats;
   const float hexagon = nut.size.nut_height;
   const float radius = 0.5f * nut.size.cap_diameter;
   const float rim = 0.475f * flats;
   const float minor = nut.major() - minorOffset(nut.size.pitch);
   const float cut = nut.size.cap_depth - minorOffset(nut.size.pitch);
   const Bore bore(nut, cut);
   const auto end = builder.ring(minor, nut.size.cap_depth);
   builder.roundCap(end, minor, true);
   builder.start(end);
   builder.to(builder.ring(nut.major(), cut));
   addBore(builder, nut, bore, builder.ring(nut.major() + bore.margin, 0.f));
   builder.to(builder.ring(rim, 0.f));
   builder.to(builder.chamferedHexagon(flats, rim, 0.f, -1.f));
   builder.to(builder.chamferedHexagon(flats, radius, hexagon, 1.f));
   builder.to(builder.ring(radius, hexagon));
   const float middle = nut.size.cap_height - radius;
   constexpr int steps = 4;
   for (int i = 0; i <= steps; ++i)
   {
      const float angle = 0.125f * tau * static_cast<float>(i) / static_cast<float>(steps);
      builder.to(builder.ring(radius * std::cos(angle), middle + radius * std::sin(angle)));
   }
   builder.domeCap(builder.last(), radius, middle);
   return builder.take();
}

PolygonMesh hexNutMesh(const NutValues& nut, int segments)
{
   PartBuilder builder(segments);
   const float flats = nut.size.across_flats;
   const float height = nut.size.nut_height;
   const float major = nut.major();
   const float rim = 0.475f * flats;
   const Bore bore(nut, height);
   const auto mouth = builder.ring(major + bore.margin, 0.f);
   builder.start(mouth);
   builder.to(builder.ring(rim, 0.f));
   builder.to(builder.chamferedHexagon(flats, rim, 0.f, -1.f));
   builder.to(builder.chamferedHexagon(flats, rim, height, 1.f));
   builder.to(builder.ring(rim, height));
   builder.to(builder.ring(major + bore.margin, height));
   builder.to(builder.ring(major, height - bore.margin));
   addBore(builder, nut, bore, mouth);
   return builder.take();
}

PolygonMesh washerMesh(const MetricSize& size, int segments)
{
   PartBuilder builder(segments);
   const float inner = 0.5f * size.washer_hole;
   const float outer = 0.5f * size.washer_diameter;
   const float height = size.washer_height;
   const float edge = 0.15f * height;
   const auto first = builder.ring(inner + edge, 0.f);
   builder.start(first);
   for (const auto& [radius, z] :
        {std::pair{outer - edge, 0.f},
         {outer, edge},
         {outer, height - edge},
         {outer - edge, height},
         {inner + edge, height},
         {inner, height - edge},
         {inner, edge}})
   {
      builder.to(builder.ring(radius, z));
   }
   builder.to(first);
   return builder.take();
}

PolygonMesh countersunkMesh(const ScrewValues& screw, int segments)
{
   PartBuilder builder(segments);
   const auto& size = screw.size;
   const float height = size.countersunk_height;
   addShaft(builder, screw, -height, -std::max(screw.length, height + 0.5f * size.diameter));
   if (builder.radius(builder.last()) < 0.5f * size.diameter - 1e-4f)
   {
      builder.to(builder.ring(0.5f * size.diameter, -height));
   }
   builder.to(builder.ring(size.diameter, 0.5f * size.diameter - height));
   builder.to(builder.ring(size.diameter, 0.f));
   addSocket(builder, size.countersunk_key, 0.f, size.countersunk_depth);
   return builder.take();
}

/// \brief a screw whose head sits on the end of the shaft in z = 0.
PolygonMesh headedMesh(const ScrewValues& screw, int segments, void (*add_head)(PartBuilder&, const MetricSize&))
{
   PartBuilder builder(segments);
   addShaft(builder, screw, 0.f, -screw.length);
   add_head(builder, screw.size);
   return builder.take();
}

PolygonMesh setScrewMesh(ScrewValues screw, int segments)
{
   PartBuilder builder(segments);
   const auto& size = screw.size;
   screw.clearance = std::min(screw.clearance, 0.04f * size.diameter);  // leaves a wall around the socket
   addShaft(builder, screw, 0.f, -std::max(screw.length, size.set_depth + 0.3f * size.diameter), ShaftTop::Open);
   addSocket(builder, size.set_key, 0.f, size.set_depth);
   return builder.take();
}

PolygonMesh rodMesh(const ScrewValues& screw, int segments)
{
   PartBuilder builder(segments);
   addShaft(builder, screw, std::max(screw.length, screw.size.diameter), 0.f, ShaftTop::Closed);
   return builder.take();
}

/// \brief which parameters a part has besides its size, in the order of its node file.
enum class Settings
{
   None,
   Nut,         // threaded, clearance
   Headless,    // length, threaded, clearance
   HeadedScrew  // length, threaded, thread length, clearance
};

struct FastenerKind
{
   std::string_view type_id;
   Settings settings;
   float (*radius)(const MetricSize&);
};

float hexagonCorner(float flats)
{
   return flats * std::numbers::inv_sqrt3_v<float>;
}

constexpr std::array<FastenerKind, 11> kinds{{
   {"socket_screw", Settings::HeadedScrew, [](const MetricSize& size) { return 0.5f * size.socket_head; }},
   {"hex_bolt", Settings::HeadedScrew, [](const MetricSize& size) { return hexagonCorner(size.across_flats); }},
   {"countersunk_screw", Settings::HeadedScrew, [](const MetricSize& size) { return size.diameter; }},
   {"button_screw", Settings::HeadedScrew, [](const MetricSize& size) { return 0.5f * size.button_head; }},
   {"set_screw", Settings::Headless, [](const MetricSize& size) { return 0.5f * size.diameter; }},
   {"threaded_rod", Settings::Headless, [](const MetricSize& size) { return 0.5f * size.diameter; }},
   {"metric_nut", Settings::Nut, [](const MetricSize& size) { return hexagonCorner(size.across_flats); }},
   {"lock_nut", Settings::Nut, [](const MetricSize& size) { return hexagonCorner(size.lock_flats); }},
   {"flange_nut", Settings::Nut, [](const MetricSize& size) { return 0.5f * size.flange_diameter; }},
   {"cap_nut", Settings::Nut, [](const MetricSize& size) { return hexagonCorner(size.across_flats); }},
   {"washer", Settings::None, [](const MetricSize& size) { return 0.5f * size.washer_diameter; }},
}};

const FastenerKind* findKind(std::string_view type_id)
{
   const auto found = std::ranges::find(kinds, type_id, &FastenerKind::type_id);
   return (found != kinds.end()) ? &*found : nullptr;
}

/// \brief returns the vertices per ring for a part: a multiple of twelve, and enough for a thread.
int ringSegments(int wanted, bool threaded)
{
   constexpr int fewest_with_thread = 48;  // with fewer the step at the ends of the helix folds
   const int rounded = 12 * std::max(1, (wanted + 6) / 12);
   return threaded ? std::max(rounded, fewest_with_thread) : rounded;
}

PolygonMesh nutMesh(std::string_view type, const NutValues& nut, int segments)
{
   if (type == "lock_nut")
   {
      return lockNutMesh(nut, segments);
   }
   if (type == "flange_nut")
   {
      return flangeNutMesh(nut, segments);
   }
   return (type == "cap_nut") ? capNutMesh(nut, segments) : hexNutMesh(nut, segments);
}

PolygonMesh screwMesh(std::string_view type, const ScrewValues& screw, int segments)
{
   if (type == "set_screw")
   {
      return setScrewMesh(screw, segments);
   }
   if (type == "threaded_rod")
   {
      return rodMesh(screw, segments);
   }
   if (type == "countersunk_screw")
   {
      return countersunkMesh(screw, segments);
   }
   if (type == "button_screw")
   {
      return headedMesh(screw, segments, addButtonHead);
   }
   return headedMesh(screw, segments, (type == "socket_screw") ? addSocketHead : addHexHead);
}
}  // namespace

bool isFastener(std::string_view type_id)
{
   return findKind(type_id) != nullptr;
}

std::optional<float> fastenerRadius(const SceneObject& part)
{
   const auto* kind = findKind(part.shape.type_id);
   if ((kind == nullptr) || part.shape.values.empty())
   {
      return std::nullopt;
   }
   return kind->radius(metricSize(part.shape.values[0].x));
}

std::optional<PolygonMesh> fastenerMesh(const SceneObject& part, int segments)
{
   const auto* kind = findKind(part.shape.type_id);
   const auto& values = part.shape.values;
   if ((kind == nullptr) || !part.modifiers.empty() || values.empty())
   {
      return std::nullopt;
   }
   const auto& size = metricSize(values[0].x);
   switch (kind->settings)
   {
      case Settings::None:
         return washerMesh(size, ringSegments(segments, false));
      case Settings::Nut:
         if (values.size() >= 3)
         {
            const NutValues nut{size, values[1].x != 0.f, values[2].x};
            return nutMesh(kind->type_id, nut, ringSegments(segments, nut.threaded));
         }
         break;
      case Settings::Headless:
         if (values.size() >= 4)
         {
            const ScrewValues screw{size, values[1].x, values[2].x != 0.f, 0.f, values[3].x};
            return screwMesh(kind->type_id, screw, ringSegments(segments, screw.threaded));
         }
         break;
      case Settings::HeadedScrew:
         if (values.size() >= 5)
         {
            const ScrewValues screw{size, values[1].x, values[2].x != 0.f, values[3].x, values[4].x};
            return screwMesh(kind->type_id, screw, ringSegments(segments, screw.threaded));
         }
         break;
   }
   return std::nullopt;
}
