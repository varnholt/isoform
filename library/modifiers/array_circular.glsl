// @node array_circular
// @name Circular Array
// @category Repeat
// @icon circular_array
// @param count float count 6 min=1 label="Copies"
// @param radius float length 20 min=0 label="Circle radius"
vec3 warp(vec3 p)
{
   float sector = 6.28318530718 / max(floor(count + 0.5), 1.0);
   float a = atan(p.y, p.x);
   a -= sector * floor(a / sector + 0.5);
   float r = length(p.xy);
   return vec3(r * cos(a) - radius, r * sin(a), p.z);
}
