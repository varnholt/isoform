// Shared distance helpers for nodes (library/primitives, modifiers, profiles, materials, masks). Part of every
// generated scene, after shaders/surface.glsl and before the node code. Node helpers must not reuse these names.
//
//   float sdRoundBox2(vec2 p, vec2 b, float r)             rounded rectangle: half size b, corner radius r
//   float sdCross2(vec2 p, float L, float W, float r)      cross of a long bar L and a short bar W
//   float sdEllipsoid(vec3 p, vec3 r)                      ellipsoid with radii r
//   float sdSegment2(vec2 p, vec2 a, vec2 b)               distance to the line segment from a to b
//   float extrudeRound(float d2, float w, float a0, float a1, float r)
//                                                          extrude a 2D distance d2 between a0 and a1 along w,
//                                                          with edge rounding r (r = 0 for sharp edges)
//   float smin(float a, float b, float k)                  smooth minimum (blend radius k)
//   float smax(float a, float b, float k)                  smooth maximum (blend radius k)

float sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float sdCross2(vec2 p, float L, float W, float r)
{
   return min(sdRoundBox2(p, vec2(L, W), r), sdRoundBox2(p, vec2(W, L), r));
}

float sdEllipsoid(vec3 p, vec3 r)
{
   float k0 = length(p / r);
   float k1 = length(p / (r * r));
   return k0 * (k0 - 1.0) / max(k1, 1e-6);
}

float sdSegment2(vec2 p, vec2 a, vec2 b)
{
   vec2 pa = p - a;
   vec2 ba = b - a;
   float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
   return length(pa - ba * h);
}

float extrudeRound(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float smin(float a, float b, float k)
{
   float h = max(k - abs(a - b), 0.0) / k;
   return min(a, b) - h * h * k * 0.25;
}

float smax(float a, float b, float k)
{
   float h = max(k - abs(a - b), 0.0) / k;
   return max(a, b) + h * h * k * 0.25;
}
