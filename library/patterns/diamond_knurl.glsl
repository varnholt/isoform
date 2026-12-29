// @node diamond_knurl
// @name Diamond Knurl
// @category Patterns
// @tags grip, handle, knob, crosshatch, checkered, DIN 82
// @order 30
// @relief strength=0.6 detail=0.6
// @param size float length 2 min=0.2 max=50 label="Size"
// @param wrap float count 3 choices=Top|Front|Side|Round label="Laid out"
// @param radius float length 10 min=0.1 max=1000 label="Radius (round)"

// Small pyramids between two sets of crossing grooves, as rolled into handles. Round it runs round the z axis; the
// number of diamonds is rounded so they meet without a seam.

float pattern(SurfaceInfo info)
{
   vec3 q = reliefLayout(info.local, wrap, radius, size);
   float across = q.x / size;
   float up = q.y / (1.7 * size);
   float left = 1.0 - abs(2.0 * fract(across + up) - 1.0);
   float right = 1.0 - abs(2.0 * fract(across - up) - 1.0);
   return q.z * min(1.25 * min(left, right), 1.0);
}
