// @node half_space
// @name Half Space
// @category Cutters
// @param offset float length 0 label="Offset along Z"
float sdf(vec3 p)
{
   // everything below the XY plane; move and rotate it to cut a model flat
   return p.z - offset;
}
