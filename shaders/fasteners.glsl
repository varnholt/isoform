// Shared shapes of the metric parts in library/primitives. Added to a scene, after the size table of
// core/metricsizes.cpp, only when one of its nodes uses a metric helper. src/core/fastenermesh.cpp builds the same
// shapes out of quads: change both together.

// hexagon with corners on the x axis: flats is the width across flats
float metricHexagon(vec2 q, float flats)
{
   const vec2 k = vec2(-0.8660254, 0.5);
   float h = 0.5 * flats;
   q = abs(q);
   q -= 2.0 * min(dot(k, q), 0.0) * k;
   return length(q - vec2(clamp(q.x, -0.5773503 * h, 0.5773503 * h), h)) * sign(q.y - h);
}

float metricIntersect(float d1, float d2)
{
   return min(max(d1, d2), 0.0) + length(max(vec2(d1, d2), 0.0));
}

float metricMinorOffset(float pitch)
{
   return 0.5412659 * pitch;
}

// solid rod with a helical ridge (ISO 60 degree profile) that winds `turns` times up from z = 0 between the radii
// base and ridge; the ridge fades in and out, so the rod is round again one pitch after the last turn
float metricThread(vec3 q, float base, float ridge, float pitch, float turns)
{
   float r = length(q.xy);
   float around = atan(q.y, q.x) / 6.28318530718;
   around -= floor(around);
   float u = q.z / pitch - around;
   float along = floor(u) + around;
   float fade = smoothstep(0.0, 0.4, along) * smoothstep(0.0, 0.4, turns - along);
   float profile = clamp((0.375 - abs(fract(u) - 0.5)) / 0.3125, 0.0, 1.0);
   float inner = min(base, ridge);
   // the ridge also fades towards the axis, which keeps the gradient bounded there
   float surface = base + (ridge - base) * fade * profile * min(r / inner, 1.0);
   float lead = pitch / (6.28318530718 * inner);
   return (r - surface) / sqrt(4.0 + 3.0 * lead * lead);
}

// turns that fit between a chamfered tip and the end of the thread; under two the shaft stays plain
float metricShaftTurns(float threaded, float pitch)
{
   return floor(threaded / pitch - 2.1);
}

// screw shaft from z = top down to z = tip; thread_length 0 threads all of it
float metricShaft(vec3 p, float choice, float top, float tip, float thread_length, bool threaded, float clearance)
{
   float pitch = metricPitch(choice);
   float major = 0.5 * metricDiameter(choice) - clearance;
   float minor = major - metricMinorOffset(pitch);
   float span = top - tip;
   float cut = thread_length > 0.0 ? min(thread_length, span) : span;
   float turns = metricShaftTurns(cut, pitch);
   float r = length(p.xy);
   float ends = max(p.z - top, tip - p.z);
   if (!threaded || turns < 2.0)
   {
      float chamfer = min(0.6 * pitch, 0.5 * span);
      return max(metricIntersect(r - major, ends), 0.7071068 * (r - major + chamfer + tip - p.z));
   }
   float start = tip + 0.5 * pitch;
   float d = max(metricThread(p - vec3(0.0, 0.0, start), minor, major, pitch, turns), ends);
   d = max(d, 0.7071068 * (r - minor + start - p.z));
   if (cut < span)
   {
      float shoulder = tip + cut;
      float shank = max(metricIntersect(r - major, p.z - top), 0.7071068 * (r - major + shoulder - p.z));
      d = min(d, shank);
   }
   return d;
}

// screw without a head from z = top down to z = tip: the thread is centred, so both ends look the same
float metricHeadless(vec3 p, float choice, float top, float tip, bool threaded, float clearance)
{
   float pitch = metricPitch(choice);
   float turns = metricShaftTurns(top - tip, pitch);
   if (!threaded || turns < 2.0)
   {
      return metricShaft(p, choice, top, tip, 0.0, false, clearance);
   }
   float major = 0.5 * metricDiameter(choice) - clearance;
   float minor = major - metricMinorOffset(pitch);
   float start = 0.5 * (top + tip - (turns + 1.0) * pitch);
   float d = max(metricThread(p - vec3(0.0, 0.0, start), minor, major, pitch, turns), max(p.z - top, tip - p.z));
   return max(d, 0.7071068 * (length(p.xy) - minor + tip + 0.5 * pitch - p.z));
}

// hexagon socket that opens at z = top, with a 45 degree entry chamfer
float metricSocket(vec3 p, float flats, float top, float depth)
{
   float entry = 0.08 * flats;
   float side = metricHexagon(p.xy, flats);
   float d = metricIntersect(side, top - depth - p.z);
   return min(d, max(0.7071068 * (side - (p.z - top + entry)), top - entry - p.z));
}

// knurled rod: count flat-topped ridges between radius and radius - depth, a quarter of each period per flank and flat.
// twist turns them by this angle per mm along z.
float metricKnurl(vec3 q, float radius, float depth, float count, float twist)
{
   float r = length(q.xy);
   float x = count * (atan(q.y, q.x) - twist * q.z) / 6.28318530718;
   float crest = clamp((0.375 - abs(fract(x + 0.375) - 0.5)) / 0.25, 0.0, 1.0);
   float valley = radius - depth;
   // the grooves fade towards the axis, which keeps the gradient bounded there
   float surface = radius - depth * (1.0 - crest) * min(r / valley, 1.0);
   float slope = depth * count / (1.57079632679 * valley);
   return (r - surface) / sqrt(1.2 + slope * slope * (1.0 + twist * twist * radius * radius));
}

// radius of the hole a screw passes through: fit 0 fine, 1 medium, 2 coarse
float metricHoleRadius(float choice, float fit)
{
   return 0.5 * (fit < 0.5 ? metricHoleFine(choice) : (fit < 1.5 ? metricHoleMedium(choice) : metricHoleCoarse(choice)));
}

// free room above and below a thread that is centred in a nut of this height
float metricBoreMargin(float height, float pitch)
{
   return 0.5 * (height - (floor(height / pitch - 1.2) + 1.0) * pitch);
}

// bore of a nut that stands on z = 0, with a chamfer at both ends
float metricBore(vec3 p, float choice, float height, bool threaded, float clearance)
{
   float pitch = metricPitch(choice);
   float major = 0.5 * metricDiameter(choice) + clearance;
   float margin = metricBoreMargin(height, pitch);
   float r = length(p.xy);
   float bore = r - major;
   if (threaded)
   {
      float turns = floor(height / pitch - 1.2);
      bore = metricThread(p - vec3(0.0, 0.0, margin), major, major - metricMinorOffset(pitch), pitch, turns);
   }
   float level = abs(p.z - 0.5 * height) - 0.5 * height;
   return min(bore, 0.7071068 * (r - major - margin - level));
}
