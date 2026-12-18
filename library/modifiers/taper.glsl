// @node taper
// @name Taper
// @category Deform
// @param amount float scalar 0.5 min=-0.99 max=0.99 label="Top scale change"
// @param height float length 20 min=0.001 label="Over height"
vec3 warp(vec3 p)
{
   float scale = 1.0 - amount * clamp(p.z / height + 0.5, 0.0, 1.0);
   return vec3(p.xy / scale, p.z);
}
float adjust(float d, vec3 p)
{
   return d * (1.0 - max(amount, 0.0));
}
