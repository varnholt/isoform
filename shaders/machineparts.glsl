// Shared shapes of the turning parts and controls in library/primitives. Added to a scene, after shaders/fasteners.glsl,
// only when one of its nodes uses a machine helper. src/core/machinemesh.cpp builds the same shapes out of quads:
// change both together.

// Turned shapes: walk along the outline in the (distance from the axis, height) plane, counter-clockwise or clockwise,
// from machineFrom over machineTo back to the first point, then read the exact distance with machineDistance.
// The state holds the last point, the squared distance and the sign.
vec4 machineFrom(vec2 q, vec2 a)
{
   vec2 w = q - a;
   return vec4(a.x, a.y, dot(w, w), 1.0);
}

vec4 machineTo(vec4 state, vec2 q, vec2 b)
{
   vec2 a = vec2(state.x, state.y);
   vec2 e = b - a;
   vec2 w = q - a;
   vec2 c = w - e * clamp(dot(w, e) / max(dot(e, e), 1e-12), 0.0, 1.0);
   bool above = q.y >= a.y;
   bool below = q.y < b.y;
   bool left = e.x * w.y > e.y * w.x;
   float turn = (above && below && left) || (!above && !below && !left) ? -1.0 : 1.0;
   return vec4(b.x, b.y, min(state.z, dot(c, c)), state.w * turn);
}

float machineDistance(vec4 state)
{
   return state.w * sqrt(state.z);
}

// ball bearings 623, 624, 625, 626, 608, 6000, 6001, 6002, 6200, 6202 (ISO 15): bore, outside diameter, width
vec3 machineBearing(float choice)
{
   int i = int(choice + 0.5);
   if (i <= 0) return vec3(3.0, 10.0, 4.0);
   if (i <= 1) return vec3(4.0, 13.0, 5.0);
   if (i <= 2) return vec3(5.0, 16.0, 5.0);
   if (i <= 3) return vec3(6.0, 19.0, 6.0);
   if (i <= 4) return vec3(8.0, 22.0, 7.0);
   if (i <= 5) return vec3(10.0, 26.0, 8.0);
   if (i <= 6) return vec3(12.0, 28.0, 8.0);
   if (i <= 7) return vec3(15.0, 32.0, 9.0);
   if (i <= 8) return vec3(10.0, 30.0, 9.0);
   return vec3(15.0, 35.0, 11.0);
}

// shaft collars for 5, 6, 8, 10 and 12 mm shafts (DIN 705 A): outside diameter, width, diameter of the set screw
vec3 machineCollar(float choice)
{
   int i = int(choice + 0.5);
   if (i <= 0) return vec3(10.0, 6.0, 3.0);
   if (i <= 1) return vec3(12.0, 8.0, 4.0);
   if (i <= 2) return vec3(16.0, 8.0, 4.0);
   if (i <= 3) return vec3(20.0, 10.0, 5.0);
   return vec3(22.0, 12.0, 6.0);
}

float machineCollarBore(float choice)
{
   int i = int(choice + 0.5);
   return i <= 1 ? 5.0 + float(i) : 4.0 + 2.0 * float(min(i, 4));
}

// a ball of radius r1 at the origin joined to one of radius r2 at height h (iq)
float machineRoundCone(vec3 p, float r1, float r2, float h)
{
   float b = (r1 - r2) / h;
   float a = sqrt(1.0 - b * b);
   vec2 q = vec2(length(p.xy), p.z);
   float k = dot(q, vec2(-b, a));
   if (k < 0.0) return length(q) - r1;
   if (k > a * h) return length(q - vec2(0.0, h)) - r2;
   return dot(q, vec2(a, b)) - r1;
}

// circle of radius r1 at the origin joined to one of radius r2 at (h, 0)
float machineDrop(vec2 q, float r1, float r2, float h)
{
   return machineRoundCone(vec3(q.y, 0.0, q.x), r1, r2, h);
}

float machineRectangle(vec2 q, vec2 half_size, float radius)
{
   vec2 d = abs(q) - half_size + radius;
   return min(max(d.x, d.y), 0.0) + length(max(d, 0.0)) - radius;
}

// Sheet metal: legs that lie on z = 0 and bends of a quarter turn whose middle line has a radius of 1.5 thicknesses.

// the rounded corners at a leg's free end, seen from above; u is measured from that end
float machineLegEnd(float u, float side, float radius)
{
   vec2 d = vec2(u, side) + radius;
   return min(max(d.x, d.y), 0.0) + length(max(d, 0.0)) - radius;
}

// a flat leg from x = start, where a bend goes on, to its free end; before the start the distance to that edge
float machineLeg(vec3 q, float start, float end, float half_width, float radius, float thickness)
{
   float side = abs(q.y) - half_width;
   float level = abs(q.z - 0.5 * thickness) - 0.5 * thickness;
   if (q.x < start) return length(vec3(start - q.x, max(side, 0.0), max(level, 0.0)));
   return metricIntersect(machineLegEnd(q.x - end, side, radius), level);
}

// a bend from a leg on z = 0 to one on x = 0
float machineBend(vec3 q, float half_width, float thickness)
{
   float radius = 2.0 * thickness;
   if (q.x > radius || q.z > radius) return 1e5;
   float level = abs(length(vec2(q.x - radius, q.z - radius)) - 1.5 * thickness) - 0.5 * thickness;
   return metricIntersect(level, abs(q.y) - half_width);
}

// distance along a row of evenly spaced places round 0 to the nearest of them
float machineRow(float x, float count, float pitch)
{
   float i = clamp(floor(x / pitch + 0.5 * count), 0.0, count - 1.0);
   return x - pitch * (i - 0.5 * (count - 1.0));
}

// the thicker end of a pipe: q is (distance from the axis, distance from the end's rim)
float machinePipeEnd(vec2 q, float inner, float collar, float len, float edge)
{
   vec4 s = machineFrom(q, vec2(inner, 0.0));
   s = machineTo(s, q, vec2(collar - edge, 0.0));
   s = machineTo(s, q, vec2(collar, edge));
   s = machineTo(s, q, vec2(collar, len - edge));
   s = machineTo(s, q, vec2(collar - edge, len));
   s = machineTo(s, q, vec2(inner, len));
   s = machineTo(s, q, vec2(inner, 0.0));
   return machineDistance(s);
}

// angle to the nearest of evenly spaced places round the axis, the first one at x
float machineSector(float angle, float count)
{
   float sector = 6.28318530718 / count;
   return angle - sector * floor(angle / sector + 0.5);
}

// a round body that stands on z = low, with a chamfer at its top
float machineStud(vec3 p, float radius, float low, float high, float edge)
{
   float r = length(p.xy) - radius;
   float level = abs(p.z - 0.5 * (low + high)) - 0.5 * (high - low);
   return max(metricIntersect(r, level), 0.7071068 * (r + p.z - high + edge));
}

float machineBox(vec3 p, vec3 half_size)
{
   vec3 d = abs(p) - half_size;
   return min(max(d.x, max(d.y, d.z)), 0.0) + length(max(d, 0.0));
}

// a hexagon nut without a thread between two heights, chamfered on both sides
float machineNut(vec3 p, float bore, float flats, float low, float high)
{
   float r = length(p.xy);
   float level = abs(p.z - 0.5 * (low + high)) - 0.5 * (high - low);
   float nut = metricIntersect(metricHexagon(p.xy, flats), level);
   return max(max(nut, 0.5 * (r - 0.475 * flats) + 0.8660254 * level), bore - r);
}

// a square plate with rounded corners, a round opening and a screw hole in every corner, seen from above
float machineHoledSquare(vec2 q, float half_size, float corner, float opening, float hole, float place)
{
   float d = machineRectangle(q, vec2(half_size), corner);
   return max(max(d, opening - length(q)), hole - length(abs(q) - place));
}

// cable glands with an M12, M16, M20, M25 or M32 thread: diameter, width across flats, thread length, widest cable
vec4 machineGland(float choice)
{
   int i = int(choice + 0.5);
   if (i <= 0) return vec4(12.0, 15.0, 8.0, 6.5);
   if (i <= 1) return vec4(16.0, 20.0, 10.0, 10.0);
   if (i <= 2) return vec4(20.0, 24.0, 10.0, 12.0);
   if (i <= 3) return vec4(25.0, 30.0, 11.0, 17.0);
   return vec4(32.0, 38.0, 12.0, 22.0);
}

// fans of 40, 60, 80, 92, 120 and 140 mm: width, distance of the screw holes, diameter of the holes
vec3 machineFan(float choice)
{
   int i = int(choice + 0.5);
   if (i <= 0) return vec3(40.0, 32.0, 3.5);
   if (i <= 1) return vec3(60.0, 50.0, 4.3);
   if (i <= 2) return vec3(80.0, 71.5, 4.3);
   if (i <= 3) return vec3(92.0, 82.5, 4.3);
   if (i <= 4) return vec3(120.0, 105.0, 4.3);
   return vec3(140.0, 124.5, 4.3);
}

// Props: boards, staves, hoops, straps, chain and rope.

// a number from 0 to 1 that differs from piece to piece; which tells the uses in one piece apart
float machineVary(float piece, float seed, float which)
{
   return fract(0.6180340 * (piece + 1.0) + 0.7548777 * seed + 0.3819660 * which * (piece + 2.0));
}

// a low domed rivet head of radius a on z = 0 that reaches depth into the sheet
float machineRivet(vec3 p, float a, float depth)
{
   return max(length(vec3(p.x, p.y, p.z + 0.5333333 * a)) - 1.1333333 * a, -p.z - depth);
}

// radius of a barrel at height z: a parabola from the ends to the belly
float machineBelly(float z, float radius, float belly, float height)
{
   float u = 2.0 * clamp(z / height, 0.0, 1.0) - 1.0;
   return belly - (belly - radius) * u * u;
}

// how much a barrel's radius changes per height at most
float machineBellySlope(float radius, float belly, float height)
{
   return 4.0 * abs(belly - radius) / height;
}

// distance past the end of a sector, whose half angle is less by b than the point's; negative inside
float machineSectorEnd(float r, float b)
{
   return b > 1.5707963 ? r : r * sin(max(b, -1.5707963));
}
