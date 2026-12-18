// @node shell
// @name Shell
// @category Surface
// @icon shell
// @param thickness float length 1.2 min=0.001 label="Wall thickness"
float adjust(float d, vec3 p)
{
   // hollows the shape inwards, so the outside stays where it was
   return abs(d + 0.5 * thickness) - 0.5 * thickness;
}
