// @node taper
// @name Taper
// @category Deform
// @param amount float scalar 0.5 min=-0.99 max=0.99 label="Top scale change"
// @param height float length 20 min=0.001 label="Over height"
vec3 warp(vec3 p)
{
   float s = 1.0 - amount * clamp(p.z / height + 0.5, 0.0, 1.0);
   return vec3(p.xy / s, p.z);
}
float adjust(float d, vec3 p)
{
   // Taper scales the cross-section by 1/s and, since s changes with height, also shears it away from the axis.
   // Space stretches by at most sqrt(1/s^2 + shear^2 + 1), so the distance shrinks by that much; dividing by
   // 1/s alone let rays and shadows step past the surface far from the axis.
   float s = 1.0 - amount * clamp(p.z / height + 0.5, 0.0, 1.0);
   float shear = step(abs(p.z / height), 0.5) * length(p.xy) * abs(amount) / (height * s * s);
   return d / sqrt(1.0 / (s * s) + shear * shear + 1.0);
}
