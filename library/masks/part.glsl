// @node part
// @name Part
// @category Masks
// @order 60
// @param number float count 1 min=1 max=64 label="Number"
float mask(SurfaceInfo info)
{
   // one part of a shape made of several, such as the windows of the Sports Car; the shape's notes list the numbers
   return (abs(surface_part - number) < 0.5) ? 1.0 : 0.0;
}
