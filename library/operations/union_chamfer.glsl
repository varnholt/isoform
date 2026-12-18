// @node union_chamfer
// @name Add, chamfer
// @mode union
// @blend chamfer
// @param radius float length 2 min=0 label="Chamfer size"
float combine(float a, float b)
{
   return min(min(a, b), (a + b - radius) * 0.70710678);
}
