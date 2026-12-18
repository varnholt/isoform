// @node cone
// @name Cone
// @category Standard Primitives
// @order 20
// @param radius1 float length 10 min=0 label="Radius 1"
// @param radius2 float length 0 min=0 label="Radius 2"
// @param height float length 20 min=0 label="Height"
// @create radius(radius1) height(height) radius(radius2)
float sdf(vec3 p)
{
   // iq's capped cone, axis along z; pivot at the centre of the base (radius 1), as in 3ds Max
   float h = 0.5 * height;
   vec2 q = vec2(length(p.xy), p.z - h);
   vec2 k1 = vec2(radius2, h);
   vec2 k2 = vec2(radius2 - radius1, 2.0 * h);
   vec2 ca = vec2(q.x - min(q.x, (q.y < 0.0) ? radius1 : radius2), abs(q.y) - h);
   vec2 cb = q - k1 + k2 * clamp(dot(k1 - q, k2) / max(dot(k2, k2), 1e-9), 0.0, 1.0);
   float s = (cb.x < 0.0 && ca.y < 0.0) ? -1.0 : 1.0;
   return s * sqrt(min(dot(ca, ca), dot(cb, cb)));
}
