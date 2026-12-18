// @node twist
// @name Twist
// @category Deform
// @icon twist
// @param angle float angle 90 label="Twist angle"
// @param height float length 20 min=0.001 label="Over height"
vec3 warp(vec3 p)
{
   float a = -angle * p.z / height;
   float c = cos(a);
   float s = sin(a);
   return vec3(c * p.x - s * p.y, s * p.x + c * p.y, p.z);
}
float adjust(float d, vec3 p)
{
   // twisting stretches space; shorten the step so the ray never skips the surface
   float rate = abs(angle) / height;
   return d / sqrt(1.0 + rate * rate * dot(p.xy, p.xy));
}
