// @node rivet_rows
// @name Rivet Rows
// @category Patterns
// @tags aircraft, ship, boiler, armour, studs, sheet metal, steampunk
// @order 100
// @relief strength=0.9 detail=0.5
// @param diameter float length 3 min=0.2 max=100 label="Head diameter"
// @param spacing float length 10 min=0.5 max=300 label="Spacing"
// @param row_spacing float length 20 min=0.5 max=1000 label="Row spacing"
// @param edge float length 0.5 min=0.05 max=10 step=0.05 label="Edge width"
// @param wrap float count 0 choices=Top|Front|Side|Round label="Laid out"
// @param radius float length 10 min=0.1 max=1000 label="Radius (round)"

// Rows of rivet heads: a short straight edge, then a low dome.

float pattern(SurfaceInfo info)
{
   vec2 period = vec2(spacing, row_spacing);
   vec3 q = reliefLayout(info.local, wrap, radius, spacing);
   float away = length(q.xy - period * (floor(q.xy / period) + 0.5)) / (0.5 * diameter);
   return q.z * clamp(0.5 * diameter * (1.0 - away) / edge, 0.0, 1.0) * (1.0 - 0.5 * min(away * away, 1.0));
}
