// @node perlage
// @name Perlage
// @category Patterns
// @order 32
// @param spot float length 7 min=0.1 label="Spot size"
// @param grain float length 0.35 min=0.01 label="Grain"
// Circular graining: rows of overlapping spots, each polished with a turning peg. Found on watch plates and old engine
// panels. Lies on faces that look up.
float pattern(SurfaceInfo info)
{
   vec2 p = info.local.xy / (0.62 * spot);
   vec2 cell = floor(p);
   float height = 0.0;
   float newest = -1.0;
   // the spot laid last lies on top: later rows, and later spots in a row
   for (int i = 0; i < 9; i++)
   {
      vec2 c = cell + vec2(float(i % 3) - 1.0, float(i / 3) - 1.0);
      float away = length(p - c - vec2(0.5 + 0.5 * mod(c.y, 2.0) - 0.25, 0.5));
      float order = 4.0 + (c.y - cell.y) * 3.0 + (c.x - cell.x);
      if ((away < 0.81) && (order > newest))
      {
         newest = order;
         height = noise(vec3(away * 0.62 * spot / grain, c * 7.3)) * 0.35 + 0.5 * away;
      }
   }
   return clamp(height, 0.0, 1.0);
}
