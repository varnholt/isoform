// @node ring
// @name Ring
// @category 2D
// @create radius(radius)
// @param radius float length 10 min=0 label="Mid radius"
// @param width float length 3 min=0 label="Ring width"
float sdf2d(vec2 p)
{
   return abs(length(p) - radius) - 0.5 * width;
}
