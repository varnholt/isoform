// @node pyramid
// @name Pyramid
// @category Prisms
// @param base float length 20 min=0.001 label="Base width"
// @param height float length 15 min=0
float sdf(vec3 p)
{
   // iq's pyramid is defined on a unit base: scale into it and back out
   float s = base;
   p /= s;
   float h = height / s;
   p.z += 0.5 * h;
   float m2 = h * h + 0.25;
   p.xy = abs(p.xy);
   p.xy = (p.y > p.x) ? p.yx : p.xy;
   p.xy -= 0.5;
   vec3 q = vec3(p.y, h * p.z - 0.5 * p.x, h * p.x + 0.5 * p.z);
   float k = max(-q.x, 0.0);
   float t = clamp((q.y - 0.5 * p.y) / (m2 + 0.25), 0.0, 1.0);
   float a = m2 * (q.x + k) * (q.x + k) + q.y * q.y;
   float b = m2 * (q.x + 0.5 * t) * (q.x + 0.5 * t) + (q.y - m2 * t) * (q.y - m2 * t);
   float d2 = (min(q.y, -q.x * m2 - q.y * 0.5) > 0.0) ? 0.0 : min(a, b);
   return s * sqrt((d2 + q.z * q.z) / m2) * sign(max(q.z, -p.z));
}
