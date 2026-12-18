// @node spindle
// @name Spindle
// @category Extended Primitives
// @order 160
// @param radius float length 10 min=0 label="Radius"
// @param height float length 30 min=0 label="Height"
// @param cap_height float length 6 min=0 label="Cap Height"
// @create radius(radius) height(height) length(cap_height)
// iq's capped cone around z = 0: radius r1 at -h, r2 at +h
float spindle_cone(vec3 p, float h, float r1, float r2)
{
   vec2 q = vec2(length(p.xy), p.z);
   vec2 k1 = vec2(r2, h);
   vec2 k2 = vec2(r2 - r1, 2.0 * h);
   vec2 ca = vec2(q.x - min(q.x, (q.y < 0.0) ? r1 : r2), abs(q.y) - h);
   vec2 cb = q - k1 + k2 * clamp(dot(k1 - q, k2) / max(dot(k2, k2), 1e-9), 0.0, 1.0);
   float s = (cb.x < 0.0 && ca.y < 0.0) ? -1.0 : 1.0;
   return s * sqrt(min(dot(ca, ca), dot(cb, cb)));
}

float sdf(vec3 p)
{
   // a cylinder with a pointed cone at each end; the height is overall, pivot at the bottom tip
   float c = clamp(cap_height, 0.0, 0.5 * height);
   float halfCap = 0.5 * c;
   float top = spindle_cone(p - vec3(0.0, 0.0, height - halfCap), halfCap, radius, 0.0);
   float bottom = spindle_cone(p - vec3(0.0, 0.0, halfCap), halfCap, 0.0, radius);
   vec2 d = vec2(length(p.xy) - radius, abs(p.z - 0.5 * height) - (0.5 * height - c));
   float body = min(max(d.x, d.y), 0.0) + length(max(d, 0.0));
   return min(body, min(top, bottom));
}
