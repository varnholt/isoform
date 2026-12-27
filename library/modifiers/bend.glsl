// @node bend
// @name Bend
// @category Deform
// @icon bend
// @param angle float angle 45 label="Bend angle"
// @param span float length 40 min=0.001 label="Over length"
vec3 warp(vec3 p)
{
   // bends the X axis up towards +Z around the origin
   float a = angle * p.x / span;
   float c = cos(a);
   float s = sin(a);
   return vec3(c * p.x + s * p.z, p.y, -s * p.x + c * p.z);
}
float adjust(float d, vec3 p)
{
   // bending stretches space by up to this much; shorten the step so the ray never lands inside a bent part
   float rate = abs(angle) / span;
   return d / (1.0 + rate * length(p.xz));
}
