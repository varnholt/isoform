// @node honeycomb
// @name Honeycomb
// @category Patterns
// @tags hexagon, hex grid, cells, grille, lightweight, sci-fi
// @order 60
// @relief strength=-1.5 detail=0.4
// @param size float length 5 min=0.5 max=200 label="Cell size"
// @param wall float length 1 min=0.05 max=100 label="Wall"
// @param edge float length 0.4 min=0.05 max=10 step=0.05 label="Edge width"
// @param wrap float count 0 choices=Top|Front|Side|Round label="Laid out"
// @param radius float length 10 min=0.1 max=1000 label="Radius (round)"

// Hexagonal pockets with walls between them. With a strength deeper than the plate the pockets go all the way through.

float pattern(SurfaceInfo info)
{
   vec3 q = reliefLayout(info.local, wrap, radius, size);
   vec2 period = size * vec2(1.0, 1.7320508);
   vec2 a = q.xy - period * (floor(q.xy / period) + 0.5);
   vec2 b = q.xy - period * floor(q.xy / period + 0.5);
   vec2 cell = abs(dot(a, a) < dot(b, b) ? a : b);
   float d = max(cell.x, 0.5 * cell.x + 0.8660254 * cell.y) - 0.5 * (size - wall);
   return q.z * clamp(0.5 - d / edge, 0.0, 1.0);
}
