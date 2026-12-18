// @node cone
// @name Cone
// @category Basic
// @param bottom_radius float length 10 min=0
// @param top_radius float length 0 min=0
// @param height float length 20 min=0
float sdf(vec3 p)
{
   // iq's capped cone, axis along z
   float h = 0.5 * height;
   vec2 q = vec2(length(p.xy), p.z);
   vec2 k1 = vec2(top_radius, h);
   vec2 k2 = vec2(top_radius - bottom_radius, 2.0 * h);
   vec2 ca = vec2(q.x - min(q.x, (q.y < 0.0) ? bottom_radius : top_radius), abs(q.y) - h);
   vec2 cb = q - k1 + k2 * clamp(dot(k1 - q, k2) / max(dot(k2, k2), 1e-9), 0.0, 1.0);
   float s = (cb.x < 0.0 && ca.y < 0.0) ? -1.0 : 1.0;
   return s * sqrt(min(dot(ca, ca), dot(cb, cb)));
}
