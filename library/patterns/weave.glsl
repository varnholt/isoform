// @node weave
// @name Weave
// @category Patterns
// @tags basket, carbon fibre, cloth, wicker, wire mesh, braided
// @order 120
// @relief strength=0.8 detail=0.4
// @param size float length 4 min=0.2 max=200 label="Strand width"
// @param wrap float count 0 choices=Top|Front|Side|Round label="Laid out"
// @param radius float length 10 min=0.1 max=1000 label="Radius (round)"

// Flat strands that pass over and under each other.

float pattern(SurfaceInfo info)
{
   vec3 q = reliefLayout(info.local, wrap, radius, 2.0 * size);
   vec2 at = q.xy / size;
   vec2 number = floor(at);
   vec2 middle = 2.0 * (at - number) - 1.0;
   vec2 round_top = 1.0 - middle * middle * middle * middle;
   vec2 wave = sin(3.14159265 * at) * (1.0 - 2.0 * mod(number.yx, 2.0));
   return q.z * max(round_top.y * (0.5 + 0.5 * wave.x), round_top.x * (0.5 - 0.5 * wave.y));
}
