// @node circle
// @name Circle
// @category 2D
// @create radius(radius)
// @param radius float length 10 min=0 label="Radius"
float sdf2d(vec2 p)
{
   return length(p) - radius;
}
