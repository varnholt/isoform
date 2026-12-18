// @node hex_prism
// @name Hex Prism
// @category Prisms
// @param radius float length 10 min=0 label="Flat-to-centre"
// @param height float length 10 min=0
float sdf(vec3 p)
{
   const vec3 k = vec3(-0.8660254, 0.5, 0.57735);
   p = abs(p);
   p.xy -= 2.0 * min(dot(k.xy, p.xy), 0.0) * k.xy;
   vec2 d = vec2(length(p.xy - vec2(clamp(p.x, -k.z * radius, k.z * radius), radius)) * sign(p.y - radius), p.z - 0.5 * height);
   return min(max(d.x, d.y), 0.0) + length(max(d, 0.0));
}
