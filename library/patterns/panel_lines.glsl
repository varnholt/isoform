// @node panel_lines
// @name Panel Lines
// @category Patterns
// @tags grooves, hull, spaceship, armour, sci-fi, plates, greeble, kitbash
// @order 110
// @relief strength=-0.6 detail=0.4
// @param panel_length float length 20 min=1 max=1000 label="Panel length"
// @param height float length 10 min=1 max=1000 label="Panel height"
// @param width float length 0.8 min=0.05 max=50 label="Line width"
// @param edge float length 0.4 min=0.05 max=10 step=0.05 label="Edge width"
// @param seed float count 1 min=0 max=999 label="Variation"
// @param wrap float count 0 choices=Top|Front|Side|Round label="Laid out"
// @param radius float length 10 min=0.1 max=1000 label="Radius (round)"

// Thin grooves that split a surface into plates of different length, row by row, as on ship hulls and armour.

float pattern(SurfaceInfo info)
{
   vec3 q = reliefLayout(info.local, wrap, radius, panel_length);
   float row = floor(q.y / height + 0.5);
   float up = abs(q.y - (row - 0.5) * height);
   up = min(up, abs(q.y - (row + 0.5) * height));
   // each row starts somewhere else, and its panels are split in two at a different place
   float start = surfaceHash(vec3(row, seed, 3.1));
   float split = mix(0.25, 0.75, surfaceHash(vec3(row, seed, 8.7)));
   float x = fract(q.x / panel_length + start);
   float side = min(min(x, 1.0 - x), abs(x - split)) * panel_length;
   return q.z * clamp(0.5 - (min(up, side) - 0.5 * width) / edge, 0.0, 1.0);
}
