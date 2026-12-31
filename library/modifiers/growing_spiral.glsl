// @node growing_spiral
// @name Growing Spiral
// @category 2D to 3D
// @icon spiral
// @param axis_offset float length 9 min=0 label="Distance from axis"
// @param turns float scalar 5 min=0.1 max=20 label="Turns"
// @param growth float scalar 1.9 min=1 max=10 step=0.05 label="Growth per turn"
// @param climb float length 10 label="Climb per turn"
// @param thickening float scalar 1 min=0.2 max=10 step=0.05 label="Section growth"
// @param tip float scalar 1 min=0 max=20 label="Pointed turns"
// @param wall float length 0.8 min=0 label="Wall (0 = solid)"
// @param lip float length 0.8 min=0 label="Lip thickness"
// @param flare float scalar 0 min=0 max=2 label="Opening flare"
// @param opening_curve float angle 0 min=-45 max=45 label="Curved opening"
// @param drawn_at float count 0 choices=Opening|Start label="Drawn size is at"

// Coils the profile round the Z axis while it grows: shells, horns, fern tips. Profile X is the distance from the
// axis, profile Y runs along it. The coil opens at +X.
//   Growth per turn       a turn is this many times as large as the one before (nautilus 3, snail 2, turret shell 1.2)
//   Climb per turn        how far the last turn climbs; the inner end lies higher, so a shell stands on its opening
//   Section growth        above 1 the section grows faster than the coil opens, as on a horn
//   Pointed turns         the first turns taper to a point
//   Wall                  makes the coil hollow, open at its end; the wall grows with the section. A turn that lies in
//                         an earlier one stops at its wall, so the inside stays one clear passage
//   Lip thickness         rounds the edge of the opening; more than half the wall gives a rolled lip
//   Curved opening        the sides of the opening reach this much further round than its outer and inner edge; below 0
//                         they stay behind. 0 cuts it straight
//   Drawn size is at      Opening: more turns add smaller ones inside. Start: more turns grow outwards.

const float coil_tau = 6.28318530718;
const float coil_flare_turns = 0.25;
const float coil_edge_turns = 0.25;           // how far round from a curved opening its edge is measured, not a flat face
const float coil_neighbourhood_turns = 0.25;  // how far round a sudden change of size still counts
const float coil_half_turn_change = 4.0;       // half a turn in radians, and some more as the change itself grows
const float coil_near_step = 0.7;              // a step up to this share of the distance from the axis turns only a little
const float coil_axis_share = 0.1;             // nearer the axis than this share of the coil's radius, steps stay this long

// the section at one place of the coil, places counted in turns from the start
struct CoilSection
{
   float size;        // how many times the drawn profile
   float size_rate;   // how much size changes per turn
   float near_rate;   // the most it changes a little further round
   float opening;     // size of the coil itself, 1 where the profile was drawn
   vec2 centre;       // where the profile's origin lies: distance from the axis, height
   float travel;      // mm the centre moves away from the axis and along it, per turn
};

struct CoilShape
{
   float axis_offset;
   float turns;
   float log_growth;
   float rise;            // height for each 1 the coil's own size changes
   float log_thickening;
   float tip;
   float flare;
   float flare_end;       // the flare's share where the coil ends: above 1 when a curved opening reaches past its turns
   float drawn_turn;      // the place where the profile has the size it was drawn
};

// where the coil ends: at its turns on the section's outer and inner edge, and `sides` turns later half way between them
struct CoilOpening
{
   float sides;
   float last;        // the furthest place the coil reaches
   float inner_edge;  // of the profile, along X
   float width;
};

CoilOpening coilOpening(float turns, float curve, float inner_edge, float outer_edge)
{
   float sides = curve / coil_tau;
   return CoilOpening(sides, turns + max(sides, 0.0), inner_edge, max(outer_edge - inner_edge, 1.0e-3));
}

// 0 at the profile's inner and outer edge, 1 half way between them
float coilSideShare(CoilOpening opening, vec2 q)
{
   float across = clamp((q.x - opening.inner_edge) / opening.width, 0.0, 1.0);
   return 4.0 * across * (1.0 - across);
}

// how far the edge runs round, in radians, for each 1 the profile's X changes: here, and at most
float coilEdgeSlope(CoilOpening opening, vec2 q)
{
   float across = clamp((q.x - opening.inner_edge) / opening.width, 0.0, 1.0);
   return 4.0 * coil_tau * opening.sides * (1.0 - 2.0 * across) / opening.width;
}

float coilSteepestEdge(CoilOpening opening)
{
   return 4.0 * coil_tau * abs(opening.sides) / opening.width;
}

CoilShape coilShape(
   float axis_offset, float turns, float growth, float climb, float thickening, float tip, float flare, float opening_curve,
   float drawn_at
)
{
   // a coil that does not grow is the limit of one that hardly does
   float per_turn = max(growth, 1.001);
   bool at_start = drawn_at > 0.5;
   float drawn_turn_grows = at_start ? (per_turn - 1.0) : (1.0 - 1.0 / per_turn);
   return CoilShape(
      axis_offset, turns, log(per_turn), climb / drawn_turn_grows, log(max(thickening, 0.01)), tip, flare,
      1.0 + max(opening_curve, 0.0) / (coil_tau * coil_flare_turns), at_start ? 0.0 : turns
   );
}

// 0..1 through the pointed start, and through the flare at the opening
float coilTipShare(CoilShape coil, float t)
{
   return (coil.tip > 0.0) ? clamp(t / coil.tip, 0.0, 1.0) : 1.0;
}

float coilFlareShare(CoilShape coil, float t)
{
   return clamp(1.0 - (coil.turns - t) / coil_flare_turns, 0.0, coil.flare_end);
}

// how fast they change the section, per turn
float coilTipRate(CoilShape coil, float share)
{
   return (share < 1.0) ? (2.0 * (1.0 - share) / coil.tip) : 0.0;
}

float coilFlareRate(CoilShape coil, float share)
{
   return 2.0 * coil.flare * share / coil_flare_turns;
}

CoilSection coilSection(CoilShape coil, float t)
{
   float from_drawn = t - coil.drawn_turn;
   float opening = exp(from_drawn * coil.log_growth);
   float grown = opening * exp(from_drawn * coil.log_thickening);
   float x = coilTipShare(coil, t);
   float point = max(x * (2.0 - x), 0.02);
   float y = coilFlareShare(coil, t);
   float flared = 1.0 + coil.flare * y * y;
   float steady_rate = (coil.log_growth + coil.log_thickening) * point * flared;
   float x_near = coilTipShare(coil, t - coil_neighbourhood_turns);
   float y_near = coilFlareShare(coil, t + coil_neighbourhood_turns);
   return CoilSection(
      grown * point * flared,
      grown * (steady_rate + coilTipRate(coil, x) * flared + point * coilFlareRate(coil, y)),
      grown * (steady_rate + coilTipRate(coil, x_near) * flared + coilFlareRate(coil, y_near)),
      opening,
      vec2(coil.axis_offset * opening, coil.rise * (1.0 - opening)),
      length(vec2(coil.axis_offset, coil.rise)) * coil.log_growth * opening
   );
}

// The distance in the half plane through the axis, made safe in space: going round, the section changes by up to
// `change` mm per radian. A step shorter than the distance from the
// axis turns only a little; a longer one never by more than half a turn.
float coilSafeDistance(float distance, float change, float radius)
{
   float tilt = change / radius;
   float magnitude = abs(distance);
   float small_step = min(magnitude / sqrt(1.0 + tilt * tilt), coil_near_step * radius);
   return sign(distance) * max(small_step, magnitude - coil_half_turn_change * change);
}

// How much a section changes going round, in mm per radian, for a point at q in the profile's own size. The outline's
// nearest point lies no further from the profile's origin, measured towards q, than reach.
float coilChange(CoilSection section, vec2 q, float outline, float origin_gap, float wall)
{
   float reach = max(length(q) - outline, origin_gap) + wall;
   return (abs(section.near_rate) * reach + section.travel) / coil_tau;
}

// How far a curved opening's edge is from q, above 0 past it, made safe in space: `past` is the angle past the edge, change
// is that of coilChange.
float coilCutDistance(CoilOpening opening, CoilSection section, float past, float change, float radius)
{
   const float sine_share = 0.9;  // of the sine to its angle, for steps up to coil_near_step of the distance from the axis
   float slope = coilSteepestEdge(opening) / section.size;
   float magnitude = sine_share * abs(past) * radius / length(vec2(1.0 + slope * change, slope * radius));
   return sign(past) * min(magnitude, coil_near_step * radius);
}

// The rounded lip along a curved edge, seen in the half plane through the edge near p: `middle` is the distance from the
// middle of the wall there, `beside` that from the plane, place the section's radius from the axis, and slope how far the
// edge runs round for each mm along the wall.
float coilLipDistance(CoilSection section, float middle, float beside, float place, float slope, float change, float thickness)
{
   float tilt = change / max(place, coil_axis_share * section.centre.x + 1.0e-4);
   return (length(vec2(middle, beside / length(vec2(1.0, slope)))) - thickness) / sqrt(1.0 + min(tilt, 1.0));
}

// where p lies as seen from the half plane at an end of the coil: distance from the axis in it, height, distance off it
vec3 coilEndPlane(vec3 p, float turn)
{
   vec2 along = vec2(cos(coil_tau * turn), sin(coil_tau * turn));
   float radial = max(dot(p.xy, along), 0.0);
   return vec3(radial, p.z, length(p.xy - along * radial));
}

float lift(vec3 p)
{
   CoilShape coil = coilShape(axis_offset, turns, growth, climb, thickening, tip, flare, opening_curve, drawn_at);
   bool hollow = wall > 0.0;
   float radius = length(p.xy);
#ifdef SHADERTOY_EXPORT
   bool curved = opening_curve != 0.0;
   CoilOpening opening = coilOpening(turns, opening_curve, 0.0, 1.0);
   float first = fract(atan(p.y, p.x) / coil_tau + coil.drawn_turn);
   // near a curved opening the coil is taken to go on past it, and its edge is cut from that
   float ahead = first - opening.last;
   bool beside_edge = curved && (abs(ahead - floor(ahead + 0.5)) < coil_edge_turns);
   vec3 end = coilEndPlane(p, opening.last - coil.drawn_turn);
   vec3 start = coilEndPlane(p, -coil.drawn_turn);

   // One loop measures all sections that can be near: the shader then holds the profile, which may be a long outline,
   // only once. First come points of the profile itself (its origin, and how far it reaches inwards and outwards), then
   // the opening, the turns above each other at this angle from the outermost in, and last the start.
   const float far = 1000.0;
   int own_points = curved ? 3 : 1;
   int outermost = int(floor(opening.last + (beside_edge ? coil_edge_turns : 0.0) - first));
   int last_step = own_points + outermost + 2;
   float origin_gap = 0.0;
   float d = far;
   for (int step_index = 0; step_index <= last_step; step_index++)
   {
      bool is_own_point = step_index < own_points;
      bool is_opening = step_index == own_points;
      bool is_start = step_index == last_step;
      float t = is_start ? 0.0 : ((is_opening || is_own_point) ? opening.last : (first + float(own_points + 1 + outermost - step_index)));
      CoilSection section = coilSection(coil, t);
      vec2 at = is_opening ? end.xy : (is_start ? start.xy : vec2(radius, p.z));
      vec2 q = (at - section.centre) / section.size;
      if (is_own_point)
      {
         q = vec2((step_index == 0) ? 0.0 : ((step_index == 1) ? -far : far), 0.0);
      }
      bool at_curve = curved && !is_opening && !is_own_point && !is_start && (opening.last - t < 0.5);

      // Near a curved edge a hollow coil's wall is asked about three times more: two points aside tell where the wall
      // faces, and with that the place of the edge, where the lip lies on it.
      vec2 facing = vec2(0.0);
      vec2 on_wall = q;
      float edge = turns;
      vec3 beside = vec3(0.0);
      CoilSection rim = section;
      float outline = 0.0;
      float rim_outline = 0.0;
      int asks = (at_curve && hollow) ? ((lip > 0.0) ? 4 : 3) : 1;
      for (int ask = 0; ask < asks; ask++)
      {
         vec2 asked = q;
         if (at_curve && (ask > 0))
         {
            float step_aside = 0.25 * wall;
            asked += (ask == 1) ? vec2(step_aside, 0.0) : vec2(0.0, step_aside);
            asked = (ask == 3) ? ((beside.xy - rim.centre) / rim.size) : asked;
         }
         float there = profile(asked);
         outline = (ask == 0) ? there : outline;
         if (at_curve)
         {
            facing.x = (ask == 1) ? (there - outline) : facing.x;
            facing.y = (ask == 2) ? (there - outline) : facing.y;
            rim_outline = there;
            if (ask == 2)
            {
               facing /= max(length(facing), 1.0e-6);
               on_wall = q - facing * clamp(outline + 0.5 * wall, -(wall + lip), wall + lip);
            }
            if (ask != 3)
            {
               edge = turns + opening.sides * coilSideShare(opening, on_wall);
               beside = coilEndPlane(p, edge - coil.drawn_turn);
               rim = coilSection(coil, edge);
            }
         }
      }

      if (is_own_point)
      {
         // above 0 when the outline does not go round the profile's origin
         origin_gap = (step_index == 0) ? max(outline, 0.0) : origin_gap;
         opening.inner_edge = (step_index == 1) ? (outline - far) : opening.inner_edge;
         opening.width = (step_index == 2) ? max(far - outline - opening.inner_edge, 1.0e-3) : opening.width;
         continue;
      }
      float change = coilChange(section, q, outline, origin_gap, wall);
      float safe_radius = max(radius, coil_axis_share * section.centre.x + 1.0e-4);
      if (is_opening)
      {
         // the section's face, or its wall with a rounded lip
         float band = section.size * (hollow ? max(outline, -(outline + wall)) : outline);
         d = beside_edge ? far : length(vec2(max(band, 0.0), end.z));
         if (hollow && (lip > 0.0) && !beside_edge)
         {
            d = min(d, length(vec2(section.size * (outline + 0.5 * wall), end.z)) - lip * section.size);
         }
         // the coil behind the opening can be nearer than its face, across the axis
         d = min(d, max(coil_near_step * max(radius, coil_axis_share * section.centre.x), band - coil_half_turn_change * change));
         continue;
      }
      if (is_start)
      {
         float start_face = length(vec2(max(section.size * outline, 0.0), start.z));
         d = min(d, coilSafeDistance(start_face, change, safe_radius));
         continue;
      }
      // each turn's hollow is cut from the turns outside it, so they end at its wall
      float whole = coilSafeDistance(section.size * outline, change, safe_radius);
      float solid = whole;
      bool at_opening = !curved && (turns - t < 0.25);
      bool at_start = t < 0.25;
      if (at_opening)
      {
         solid = max(solid, -end.z);
      }
      if (at_curve)
      {
         // a wall ends all at once, with the edge its middle has there
         solid = max(solid, coilCutDistance(opening, section, coil_tau * (t - edge), change, radius));
      }
      if (at_start)
      {
         solid = max(solid, -start.z);
      }
      if (hollow)
      {
         float hollow_part = coilSafeDistance(section.size * (outline + wall), change, safe_radius);
         if (at_start)
         {
            hollow_part = max(hollow_part, wall * section.size - start.z);
         }
         // the lip belongs to the turn that ends there
         if (opening.last - t > 0.5)
         {
            d = max(d, -hollow_part);
         }
         solid = max(solid, -hollow_part);
         if (at_curve && (lip > 0.0))
         {
            float middle = rim.size * (rim_outline + 0.5 * wall);
            float slope = coilEdgeSlope(opening, on_wall) * facing.y * beside.x / rim.size;
            float rounded = coilLipDistance(rim, middle, beside.z, beside.x, slope, change, lip * rim.size);
            // far off, the lip is no nearer than the coil it lies on
            float beyond = whole - lip * max(section.size, rim.size);
            solid = min(solid, max(min(rounded, coil_near_step * safe_radius), beyond));
         }
      }
      d = min(d, solid);
   }
   return d;
#else
   // above 0 when the outline does not go round the profile's origin
   float origin_gap = max(profile(vec2(0.0)), 0.0);

   bool curved = opening_curve != 0.0;
   const float far = 1000.0;
   vec2 edges = curved ? vec2(profile(vec2(-far, 0.0)) - far, far - profile(vec2(far, 0.0))) : vec2(0.0);
   CoilOpening opening = coilOpening(turns, opening_curve, edges.x, edges.y);
   float first = fract(atan(p.y, p.x) / coil_tau + coil.drawn_turn);
   // near a curved opening the coil is taken to go on past it, and its edge is cut from that
   float ahead = first - opening.last;
   bool beside_edge = curved && (abs(ahead - floor(ahead + 0.5)) < coil_edge_turns);

   // the opening: the section's face, or its wall with a rounded lip
   vec3 end = coilEndPlane(p, opening.last - coil.drawn_turn);
   CoilSection section = coilSection(coil, opening.last);
   vec2 q = (end.xy - section.centre) / section.size;
   float outline = profile(q);
   float band = section.size * (hollow ? max(outline, -(outline + wall)) : outline);
   float d = beside_edge ? far : length(vec2(max(band, 0.0), end.z));
   if (hollow && (lip > 0.0) && !beside_edge)
   {
      d = min(d, length(vec2(section.size * (outline + 0.5 * wall), end.z)) - lip * section.size);
   }
   // the coil behind the opening can be nearer than its face, across the axis
   float change = coilChange(section, q, outline, origin_gap, wall);
   d = min(d, max(coil_near_step * max(radius, coil_axis_share * section.centre.x), band - coil_half_turn_change * change));

   // The turns above each other at this angle, from the outermost in. Each one's hollow is cut from the turns outside
   // it, so they end at its wall.
   vec3 start = coilEndPlane(p, -coil.drawn_turn);
   float outermost = opening.last + (beside_edge ? coil_edge_turns : 0.0);
   for (int i = int(floor(outermost - first)); i >= 0; --i)
   {
      float t = first + float(i);
      section = coilSection(coil, t);
      q = (vec2(radius, p.z) - section.centre) / section.size;
      outline = profile(q);
      change = coilChange(section, q, outline, origin_gap, wall);
      float safe_radius = max(radius, coil_axis_share * section.centre.x + 1.0e-4);
      float whole = coilSafeDistance(section.size * outline, change, safe_radius);
      float solid = whole;
      bool at_curve = curved && (opening.last - t < 0.5);
      bool at_opening = !curved && (turns - t < 0.25);
      // a wall ends all at once, with the edge its middle has there
      vec2 facing = vec2(0.0);
      vec2 on_wall = q;
      if (at_curve && hollow)
      {
         float step_aside = 0.25 * wall;
         facing = vec2(profile(q + vec2(step_aside, 0.0)), profile(q + vec2(0.0, step_aside))) - outline;
         facing /= max(length(facing), 1.0e-6);
         on_wall = q - facing * clamp(outline + 0.5 * wall, -(wall + lip), wall + lip);
      }
      float edge = turns + opening.sides * coilSideShare(opening, on_wall);
      bool at_start = t < 0.25;
      if (at_opening)
      {
         solid = max(solid, -end.z);
      }
      if (at_curve)
      {
         solid = max(solid, coilCutDistance(opening, section, coil_tau * (t - edge), change, radius));
      }
      if (at_start)
      {
         solid = max(solid, -start.z);
      }
      if (hollow)
      {
         float hollow_part = coilSafeDistance(section.size * (outline + wall), change, safe_radius);
         if (at_start)
         {
            hollow_part = max(hollow_part, wall * section.size - start.z);
         }
         // the lip belongs to the turn that ends there
         if (opening.last - t > 0.5)
         {
            d = max(d, -hollow_part);
         }
         solid = max(solid, -hollow_part);
         if (at_curve && (lip > 0.0))
         {
            vec3 beside = coilEndPlane(p, edge - coil.drawn_turn);
            CoilSection rim = coilSection(coil, edge);
            float middle = rim.size * (profile((beside.xy - rim.centre) / rim.size) + 0.5 * wall);
            float slope = coilEdgeSlope(opening, on_wall) * facing.y * beside.x / rim.size;
            float rounded = coilLipDistance(rim, middle, beside.z, beside.x, slope, change, lip * rim.size);
            // far off, the lip is no nearer than the coil it lies on
            float beyond = whole - lip * max(section.size, rim.size);
            solid = min(solid, max(min(rounded, coil_near_step * safe_radius), beyond));
         }
      }
      d = min(d, solid);
   }

   section = coilSection(coil, 0.0);
   q = (start.xy - section.centre) / section.size;
   outline = profile(q);
   change = coilChange(section, q, outline, origin_gap, wall);
   float start_face = length(vec2(max(section.size * outline, 0.0), start.z));
   return min(d, coilSafeDistance(start_face, change, max(radius, coil_axis_share * section.centre.x + 1.0e-4)));
#endif
}

// Part 0 is the outside, part 1 the inside of a hollow coil, where the mask Inside puts its layer: all that lies within
// the wall of a turn, also what shows there of the turn before. Rows run round the section, with the seam on the side of
// the axis, and follow each other along the coil.
SurfaceCoordinates coordinates(vec3 p, SurfaceCoordinates shape)
{
   CoilShape coil = coilShape(axis_offset, turns, growth, climb, thickening, tip, flare, opening_curve, drawn_at);
   float radius = length(p.xy);
   float first = fract(atan(p.y, p.x) / coil_tau + coil.drawn_turn);
#ifdef SHADERTOY_EXPORT
   // One loop for all looks at the profile, as in lift(): first how far it reaches to its four sides, which gives its
   // size, then the turn whose surface the point lies on. Just past a straight opening that is the lip's.
   const int sides = 4;
   const float far = 1000.0;
   bool curved = opening_curve != 0.0;
   CoilOpening opening = coilOpening(turns, opening_curve, 0.0, 1.0);
   vec3 end = coilEndPlane(p, opening.last - coil.drawn_turn);
   vec3 start = coilEndPlane(p, -coil.drawn_turn);
   int outermost = int(floor(opening.last + (curved ? coil_edge_turns : 0.0) - first));
   float outwards = 0.0;
   float mean_reach = far;
   CoilSection section = coilSection(coil, opening.last);
   vec2 q = vec2(0.0);
   float nearest = far;
   float place = opening.last;
   bool hollow = wall > 0.0;
   bool lip_inside = false;
   bool within = false;
   for (int step_index = 0; step_index <= sides + 1 + outermost; step_index++)
   {
      bool is_side = step_index < sides;
      bool is_opening = step_index == sides;
      float t = (is_side || is_opening) ? opening.last : (first + float(outermost + sides + 1 - step_index));
      CoilSection here = coilSection(coil, t);
      vec2 at = ((is_opening ? end.xy : vec2(radius, p.z)) - here.centre) / here.size;
      if (is_side)
      {
         float along = ((step_index & 1) == 0) ? far : -far;
         at = (step_index < 2) ? vec2(along, 0.0) : vec2(0.0, along);
      }
      else if (curved && !is_opening)
      {
         float past = coil_tau * (t - turns - opening.sides * coilSideShare(opening, at));
         if (past * radius > (max(lip, wall) + 0.02 * opening.width) * here.size)
         {
            continue;  // past the edge there is no coil
         }
      }
      float outline = profile(at);
      if (is_side)
      {
         mean_reach -= outline / float(sides);
         outwards = (step_index == 0) ? (far - outline) : outwards;
         opening.inner_edge = (step_index == 1) ? (outline - far) : opening.inner_edge;
         opening.width = max(outwards - opening.inner_edge, 1.0e-3);
         continue;
      }
      bool is_inside = hollow && (outline < -0.5 * wall);
      bool on_start_cap = (t < 0.25) && (start.z < 0.5 * wall * here.size);
      lip_inside = is_opening ? is_inside : lip_inside;
      within = within || (!is_opening && is_inside && !on_start_cap);
      float gap = min(abs(outline), abs(outline + wall)) * here.size;
      gap = is_opening ? (curved ? far : length(vec2(gap, end.z))) : gap;
      if (is_opening || (gap < nearest))
      {
         nearest = gap;
         place = t;
         section = here;
         q = at;
      }
   }
#else
   // the profile's size, from how far it reaches to its four sides
   const float far = 1000.0;
   float outwards = far - profile(vec2(far, 0.0));
   float to_inner_edge = profile(vec2(-far, 0.0));
   float mean_reach = 0.25 * (outwards + 3.0 * far - to_inner_edge - profile(vec2(0.0, far)) - profile(vec2(0.0, -far)));
   bool curved = opening_curve != 0.0;
   CoilOpening opening = coilOpening(turns, opening_curve, to_inner_edge - far, outwards);
   // the turn whose surface the point lies on; just past a straight opening it is the lip's
   vec3 end = coilEndPlane(p, opening.last - coil.drawn_turn);
   CoilSection section = coilSection(coil, opening.last);
   vec2 q = (end.xy - section.centre) / section.size;
   float outline = profile(q);
   float nearest = length(vec2(min(abs(outline), abs(outline + wall)) * section.size, end.z));
   nearest = curved ? far : nearest;
   float place = opening.last;
   bool hollow = wall > 0.0;
   bool lip_inside = hollow && (outline < -0.5 * wall);
   bool within = false;
   vec3 start = coilEndPlane(p, -coil.drawn_turn);
   float outermost = opening.last + (curved ? coil_edge_turns : 0.0);
   for (int i = int(floor(outermost - first)); i >= 0; --i)
   {
      float t = first + float(i);
      CoilSection here = coilSection(coil, t);
      vec2 at = (vec2(radius, p.z) - here.centre) / here.size;
      float past = coil_tau * (t - turns - opening.sides * coilSideShare(opening, at));
      if (curved && (past * radius > (max(lip, wall) + 0.02 * opening.width) * here.size))
      {
         continue;  // past the edge there is no coil
      }
      outline = profile(at);
      bool on_start_cap = (t < 0.25) && (start.z < 0.5 * wall * here.size);
      within = within || (hollow && (outline < -0.5 * wall) && !on_start_cap);
      float gap = min(abs(outline), abs(outline + wall)) * here.size;
      if (gap < nearest)
      {
         nearest = gap;
         place = t;
         section = here;
         q = at;
      }
   }
#endif
   // lengths along the coil are those of its outer side
   float turn_length = length(vec3(coil_tau * (axis_offset + outwards), coil.log_growth * vec2(axis_offset, coil.rise)));
   float start_opening = exp(-coil.drawn_turn * coil.log_growth);
   float end_opening = exp((opening.last - coil.drawn_turn) * coil.log_growth);
   bool on_lip = !curved && (place == turns);
   return SurfaceCoordinates(
      (within || (on_lip && lip_inside)) ? 1.0 : 0.0,
      turn_length * (section.opening - start_opening) / coil.log_growth,
      turn_length * (end_opening - start_opening) / coil.log_growth,
      fract(atan(q.y, q.x) / coil_tau + 0.5),
      coil_tau * mean_reach * section.size,
      coil_tau * mean_reach * section.size_rate / (turn_length * section.opening)
   );
}
