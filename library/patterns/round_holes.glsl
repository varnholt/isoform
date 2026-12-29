// @node round_holes
// @name Round Holes
// @category Patterns
// @tags perforated, grille, speaker, sieve, punched, dots, studs
// @order 70
// @relief strength=-1.5 detail=0.4
// @param spacing float length 5 min=0.5 max=200 label="Spacing"
// @param diameter float length 3 min=0.1 max=200 label="Diameter"
// @param edge float length 0.4 min=0.05 max=10 step=0.05 label="Edge width"
// @param staggered bool scalar 1 label="Staggered"
// @param wrap float count 0 choices=Top|Front|Side|Round label="Laid out"
// @param radius float length 10 min=0.1 max=1000 label="Radius (round)"

// Rows of round pockets, as in perforated metal; deeper than the plate they are holes. A positive strength makes studs.

float pattern(SurfaceInfo info)
{
   vec3 q = reliefLayout(info.local, wrap, radius, spacing);
   vec2 period = spacing * vec2(1.0, staggered != 0 ? 1.7320508 : 1.0);
   float d = length(q.xy - period * (floor(q.xy / period) + 0.5));
   if (staggered != 0)
   {
      d = min(d, length(q.xy - period * floor(q.xy / period + 0.5)));
   }
   return q.z * clamp(0.5 - (d - 0.5 * diameter) / edge, 0.0, 1.0);
}
