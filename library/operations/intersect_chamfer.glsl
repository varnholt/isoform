// @node intersect_chamfer
// @name Intersect, chamfer
// @mode intersect
// @blend chamfer
// @param radius float length 2 min=0 label="Chamfer size"
float combine(float a, float b)
{
   return max(max(a, b), (a + b + radius) * 0.70710678);
}
