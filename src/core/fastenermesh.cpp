#include "core/fastenermesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/glm.hpp>
#include <numbers>
#include <utility>
#include <vector>

#include "core/metricsizes.h"
#include "core/partbuilder.h"
#include "core/wingnutmesh.h"

namespace
{
constexpr float tau = 2.f * std::numbers::pi_v<float>;

float minorOffset(float pitch)
{
   return 0.5412659f * pitch;
}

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

/// \brief a hexagon nut or a standoff with a thread all the way through.
PolygonMesh hexNutMesh(const NutValues& nut, float height, int segments)
{
   PartBuilder builder(segments);
   const float flats = nut.size.across_flats;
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

PolygonMesh squareNutMesh(const NutValues& nut, int segments)
{
   PartBuilder builder(segments);
   const float width = nut.size.across_flats;
   const float height = nut.size.square_height;
   const float rim = 0.475f * width;
   const Bore bore(nut, height);
   const auto outline = [width](float angle) { return 0.5f * width / std::max(std::abs(std::cos(angle)), std::abs(std::sin(angle))); };
   const auto mouth = builder.ring(nut.major() + bore.margin, 0.f);
   builder.start(mouth);
   builder.to(builder.shapedRing(outline, [](float) { return 0.f; }));
   builder.to(builder.shapedRing(outline, [&](float angle) { return height - (outline(angle) - rim) * std::numbers::inv_sqrt3_v<float>; }));
   builder.to(builder.ring(rim, height));
   builder.to(builder.ring(nut.major() + bore.margin, height));
   builder.to(builder.ring(nut.major(), height - bore.margin));
   addBore(builder, nut, bore, mouth);
   return builder.take();
}

PolygonMesh wingNutMesh(const NutValues& nut, int segments)
{
   PartBuilder builder(segments);
   const float height = nut.size.wing_base;
   const Bore bore(nut, height);
   const auto mouth = builder.ring(nut.major() + bore.margin, 0.f);
   builder.start(mouth);
   addWingedHub(builder, nut.size);
   builder.to(builder.ring(nut.major() + bore.margin, height));
   builder.to(builder.ring(nut.major(), height - bore.margin));
   addBore(builder, nut, bore, mouth);
   return builder.take();
}

/// \brief the flat-topped ridges of metricKnurl() in shaders/fasteners.glsl; their edges lie on every fourth of a period.
struct Knurl
{
   float radius;
   float depth;
   int count;

   float at(float angle) const
   {
      const float x = static_cast<float>(count) * angle / tau + 0.375f;
      const float crest = std::clamp((0.375f - std::abs(x - std::floor(x) - 0.5f)) / 0.25f, 0.f, 1.f);
      return radius - depth * (1.f - crest);
   }
};

/// \brief adds a knurled band between two heights, with a 45 degree chamfer at both ends that starts on the radius core.
/// The ridges lean from the angle `from` at the lower end to the angle `to` at the upper end.
void addKnurl(PartBuilder& builder, const Knurl& knurl, float core, float low, float high, float from, float to, int rows)
{
   const auto ring = [&](auto radius, auto height)
   {
      return builder.placedRing(
         [&](int i)
         {
            const float angle = tau * static_cast<float>(i) / static_cast<float>(builder.segments());
            const float z = height(angle);
            const float turned = angle + glm::mix(from, to, (z - low) / (high - low));
            return glm::vec3(radius(angle) * std::cos(turned), radius(angle) * std::sin(turned), z);
         }
      );
   };
   const auto ridges = [&](float angle) { return knurl.at(angle); };
   const auto round = [core](float) { return core; };
   builder.to(ring(round, [low](float) { return low; }));
   for (int row = 0; row <= rows; ++row)
   {
      const float share = static_cast<float>(row) / static_cast<float>(rows);
      builder.to(ring(
         ridges,
         [&](float angle)
         {
            const float chamfer = knurl.at(angle) - core;
            return glm::mix(low + chamfer, high - chamfer, share);
         }
      ));
   }
   builder.to(ring(round, [high](float) { return high; }));
}

constexpr int insert_ridges = 24;
constexpr int thumb_ridges = 30;

/// \brief built standing on z = 0, then moved down so its opening lies there.
PolygonMesh insertMesh(NutValues nut, int segments)
{
   PartBuilder builder(segments);
   const auto& size = nut.size;
   nut.clearance = std::min(nut.clearance, 0.04f * size.diameter);
   const float length = size.insert_length;
   const float radius = 0.5f * size.insert_diameter;
   const float core = 0.88f * radius;
   const float band = 0.34f * length;
   const float lean = 0.45f / radius * band;
   const Knurl knurl{radius, 0.06f * radius, insert_ridges};
   const Bore bore(nut, length);
   const auto mouth = builder.ring(nut.major() + bore.margin, 0.f);
   builder.start(mouth);
   builder.to(builder.ring(0.84f * radius, 0.f));
   builder.to(builder.ring(core, 0.04f * radius));
   addKnurl(builder, knurl, core, 0.16f * length, 0.16f * length + band, 0.f, lean, 3);
   addKnurl(builder, knurl, core, 0.6f * length, 0.6f * length + band, lean, 0.f, 3);
   builder.to(builder.ring(core, length));
   builder.to(builder.ring(nut.major() + bore.margin, length));
   builder.to(builder.ring(nut.major(), length - bore.margin));
   addBore(builder, nut, bore, mouth);
   auto mesh = builder.take();
   for (auto& position : mesh.positions)
   {
      position.z -= length;
   }
   return mesh;
}

/// \brief one turn of a square bar. Its two ends lie in planes on both sides of the -y axis, so each vertex of a section
/// has its own angle.
PolygonMesh springWasherMesh(const MetricSize& size, int segments)
{
   PartBuilder builder(segments);
   const float inner = 0.5f * size.spring_hole;
   const float outer = 0.5f * size.spring_diameter;
   const float thick = size.spring_thickness;
   const float edge = 0.12f * thick;
   const float slit = 0.2f * thick;
   const std::array<glm::vec2, 8> section{
      {{inner + edge, 0.f},
       {outer - edge, 0.f},
       {outer, edge},
       {outer, thick - edge},
       {outer - edge, thick},
       {inner + edge, thick},
       {inner, thick - edge},
       {inner, edge}}
   };
   std::vector<Ring> sections;
   for (int i = 0; i <= segments; ++i)
   {
      auto& ring = sections.emplace_back();
      for (const auto& corner : section)
      {
         const float first = std::asin(slit / corner.x);
         const float angle = glm::mix(first, tau - first, static_cast<float>(i) / static_cast<float>(segments));
         ring.push_back(builder.add({corner.x * std::sin(angle), -corner.x * std::cos(angle), corner.y + thick * angle / tau}));
      }
   }
   for (size_t i = 0; i + 1 < sections.size(); ++i)
   {
      for (size_t k = 0; k < section.size(); ++k)
      {
         const size_t next = (k + 1) % section.size();
         builder.face(sections[i][k], sections[i + 1][k], sections[i + 1][next], sections[i][next], false);
      }
   }
   for (const bool end : {false, true})
   {
      const auto& ring = end ? sections.back() : sections.front();
      builder.face(ring[0], ring[1], ring[2], ring[7], end);
      builder.face(ring[7], ring[2], ring[3], ring[6], end);
      builder.face(ring[6], ring[3], ring[4], ring[5], end);
   }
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

/// \brief the six-lobed socket and rounded edge of library/primitives/pan_screw.glsl.
void addPanHead(PartBuilder& builder, const MetricSize& size)
{
   const float radius = 0.5f * size.pan_head;
   const float height = size.pan_height;
   const float edge = 0.5f * height;
   const float entry = 0.04f * size.lobe_key;
   builder.to(builder.ring(radius, 0.f));
   constexpr int steps = 6;
   for (int i = 0; i <= steps; ++i)
   {
      const float angle = 0.25f * tau * static_cast<float>(i) / static_cast<float>(steps);
      builder.to(builder.ring(radius - edge + edge * std::cos(angle), height - edge + edge * std::sin(angle)));
   }
   const auto lobes = [&](float wider, float z)
   {
      return builder.shapedRing(
         [&, wider](float angle) { return size.lobe_key * (0.43f + 0.07f * std::cos(6.f * angle)) + wider; }, [z](float) { return z; }
      );
   };
   builder.to(lobes(entry, height));
   builder.to(lobes(0.f, height - entry));
   builder.to(lobes(0.f, height - size.lobe_depth));
   builder.cap(builder.last(), false);
}

void addThumbHead(PartBuilder& builder, const MetricSize& size)
{
   const float radius = 0.5f * size.thumb_head;
   const float core = 0.92f * radius;
   const float low = size.thumb_height - size.thumb_grip;
   builder.to(builder.ring(0.5f * size.thumb_shoulder, 0.f));
   builder.to(builder.ring(0.5f * size.thumb_shoulder, low));
   addKnurl(builder, {radius, 0.045f * radius, thumb_ridges}, core, low, size.thumb_height, 0.f, 0.f, 1);
   builder.roundCap(builder.last(), core, false);
}

PolygonMesh domeRivetMesh(const ScrewValues& rivet, int segments)
{
   PartBuilder builder(segments);
   const float diameter = rivet.size.diameter;
   const float ball = 0.9380208f * diameter;
   const float middle = 0.6f * diameter - ball;
   addShaft(builder, rivet, 0.f, -rivet.length);
   const float first = std::asin(-middle / ball);
   constexpr int steps = 5;
   for (int i = 0; i <= steps; ++i)
   {
      const float angle = glm::mix(first, 0.18f * tau, static_cast<float>(i) / static_cast<float>(steps));
      builder.to(builder.ring(ball * std::cos(angle), (i == 0) ? 0.f : middle + ball * std::sin(angle)));
   }
   builder.domeCap(builder.last(), ball, middle);
   return builder.take();
}

PolygonMesh flatRivetMesh(const ScrewValues& rivet, int segments)
{
   PartBuilder builder(segments);
   const float diameter = rivet.size.diameter;
   const float radius = 0.875f * diameter;
   const float land = 0.05f * diameter;
   const float height = land + 0.4886971f * diameter;
   addShaft(builder, rivet, -height, -std::max(rivet.length, height + 0.5f * diameter));
   builder.to(builder.ring(radius, -land));
   builder.to(builder.ring(radius, 0.f));
   builder.roundCap(builder.last(), radius, false);
   return builder.take();
}

/// \brief a hexagon with a stud below and a bore from the top that ends inside.
PolygonMesh studStandoffMesh(const NutValues& nut, float height, float stud, int segments)
{
   PartBuilder builder(segments);
   const auto& size = nut.size;
   const float flats = size.across_flats;
   const float rim = 0.475f * flats;
   const float minor = nut.major() - minorOffset(size.pitch);
   const float depth = std::min(height - 1.5f * size.pitch, 2.5f * size.diameter);
   const float cut = depth - minorOffset(size.pitch);
   const Bore bore(nut, cut);
   addShaft(builder, {size, stud, nut.threaded, 0.f, nut.clearance}, 0.f, -stud);
   builder.to(builder.ring(rim, 0.f));
   builder.to(builder.chamferedHexagon(flats, rim, 0.f, -1.f));
   builder.to(builder.chamferedHexagon(flats, rim, height, 1.f));
   builder.to(builder.ring(rim, height));
   builder.to(builder.ring(nut.major() + bore.margin, height));
   builder.to(builder.ring(nut.major(), height - bore.margin));
   if (nut.threaded)
   {
      builder.thread({nut.major(), minor, size.pitch, height - cut + bore.margin, bore.turns}, true);
   }
   builder.to(builder.ring(nut.major(), height - cut));
   builder.to(builder.ring(minor, height - depth));
   builder.roundCap(builder.last(), minor, false);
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
   Nut,          // threaded, clearance
   Headless,     // length, threaded, clearance
   HeadedScrew,  // length, threaded, thread length, clearance
   Rivet,        // length
   Standoff      // length, stud length, threaded, clearance
};

struct FastenerKind
{
   std::string_view type_id;
   Settings settings;
   float (*radius)(const MetricSize&);
   int step = 12;  // the vertices per ring are a multiple of this
};

float hexagonCorner(float flats)
{
   return flats * std::numbers::inv_sqrt3_v<float>;
}

constexpr std::array<FastenerKind, 20> kinds{{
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
   {"pan_screw", Settings::HeadedScrew, [](const MetricSize& size) { return 0.5f * size.pan_head; }, 24},
   {"thumb_screw", Settings::HeadedScrew, [](const MetricSize& size) { return 0.5f * size.thumb_head; }, 4 * thumb_ridges},
   {"square_nut", Settings::Nut, [](const MetricSize& size) { return 0.5f * std::numbers::sqrt2_v<float> * size.across_flats; }, 24},
   {"wing_nut", Settings::Nut, [](const MetricSize& size) { return 0.5f * size.wing_hub; }, 24},
   {"spring_washer", Settings::None, [](const MetricSize& size) { return 0.5f * size.spring_diameter; }},
   {"heat_insert", Settings::Nut, [](const MetricSize& size) { return 0.5f * size.insert_diameter; }, 4 * insert_ridges},
   {"standoff", Settings::Standoff, [](const MetricSize& size) { return hexagonCorner(size.across_flats); }},
   {"dome_rivet", Settings::Rivet, [](const MetricSize& size) { return 0.875f * size.diameter; }},
   {"flat_rivet", Settings::Rivet, [](const MetricSize& size) { return 0.875f * size.diameter; }},
}};

const FastenerKind* findKind(std::string_view type_id)
{
   const auto found = std::ranges::find(kinds, type_id, &FastenerKind::type_id);
   return (found != kinds.end()) ? &*found : nullptr;
}

/// \brief returns the vertices per ring for a part: a multiple of its step, and enough for a thread.
int ringSegments(int wanted, bool threaded, int step)
{
   constexpr int fewest_with_thread = 48;  // with fewer the step at the ends of the helix folds
   const int rounded = step * std::max(1, (wanted + step / 2) / step);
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
   if (type == "square_nut")
   {
      return squareNutMesh(nut, segments);
   }
   if (type == "wing_nut")
   {
      return wingNutMesh(nut, segments);
   }
   if (type == "heat_insert")
   {
      return insertMesh(nut, segments);
   }
   return (type == "cap_nut") ? capNutMesh(nut, segments) : hexNutMesh(nut, nut.size.nut_height, segments);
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
   if (type == "pan_screw")
   {
      return headedMesh(screw, segments, addPanHead);
   }
   if (type == "thumb_screw")
   {
      return headedMesh(screw, segments, addThumbHead);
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
      {
         const int around = ringSegments(segments, false, kind->step);
         return (kind->type_id == "spring_washer") ? springWasherMesh(size, around) : washerMesh(size, around);
      }
      case Settings::Nut:
         if (values.size() >= 3)
         {
            const NutValues nut{size, values[1].x != 0.f, values[2].x};
            return nutMesh(kind->type_id, nut, ringSegments(segments, nut.threaded, kind->step));
         }
         break;
      case Settings::Headless:
         if (values.size() >= 4)
         {
            const ScrewValues screw{size, values[1].x, values[2].x != 0.f, 0.f, values[3].x};
            return screwMesh(kind->type_id, screw, ringSegments(segments, screw.threaded, kind->step));
         }
         break;
      case Settings::HeadedScrew:
         if (values.size() >= 5)
         {
            const ScrewValues screw{size, values[1].x, values[2].x != 0.f, values[3].x, values[4].x};
            return screwMesh(kind->type_id, screw, ringSegments(segments, screw.threaded, kind->step));
         }
         break;
      case Settings::Rivet:
         if (values.size() >= 2)
         {
            const ScrewValues rivet{size, values[1].x, false, 0.f, 0.f};
            const int around = ringSegments(segments, false, kind->step);
            return (kind->type_id == "dome_rivet") ? domeRivetMesh(rivet, around) : flatRivetMesh(rivet, around);
         }
         break;
      case Settings::Standoff:
         if (values.size() >= 5)
         {
            const NutValues nut{size, values[3].x != 0.f, values[4].x};
            const float height = std::max(values[1].x, 1.2f * size.diameter);
            const float stud = values[2].x;
            const int around = ringSegments(segments, nut.threaded, kind->step);
            return (stud > 0.f) ? studStandoffMesh(nut, height, stud, around) : hexNutMesh(nut, height, around);
         }
         break;
   }
   return std::nullopt;
}
