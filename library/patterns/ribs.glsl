// @node ribs
// @name Ribs
// @category Patterns
// @tags grooves, fins, stripes, corrugated, lines, cooling
// @order 50
// @relief strength=1 detail=0.5
// @param spacing float length 5 min=0.2 max=200 label="Spacing"
// @param width float length 2.5 min=0.1 max=200 label="Rib width"
// @param edge float length 0.5 min=0.05 max=10 step=0.05 label="Edge width"
// @param direction float count 0 choices=Across|Along label="Direction"
// @param wrap float count 0 choices=Top|Front|Side|Round label="Laid out"
// @param radius float length 10 min=0.1 max=1000 label="Radius (round)"

// Parallel ribs with sloped sides. A negative strength turns them into grooves.

float pattern(SurfaceInfo info)
{
   vec3 q = reliefLayout(info.local, wrap, radius, spacing);
   float along = direction < 0.5 ? q.y : q.x;
   return q.z * clamp(0.5 - (abs(fract(along / spacing) - 0.5) * spacing - 0.5 * width) / edge, 0.0, 1.0);
}
