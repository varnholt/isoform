// @node straight_knurl
// @name Straight Knurl
// @category Patterns
// @tags grip, handle, knob, grooves, flutes, serrated, DIN 82
// @order 40
// @relief strength=0.5 detail=0.6
// @param size float length 2 min=0.2 max=50 label="Size"
// @param wrap float count 3 choices=Top|Front|Side|Round label="Laid out"
// @param radius float length 10 min=0.1 max=1000 label="Radius (round)"

// Flat-topped ridges along the z axis, as on knobs and thumb screws.

float pattern(SurfaceInfo info)
{
   vec3 q = reliefLayout(info.local, wrap, radius, size);
   return q.z * clamp(1.6 * (1.0 - abs(2.0 * fract(q.x / size) - 1.0)) - 0.3, 0.0, 1.0);
}
