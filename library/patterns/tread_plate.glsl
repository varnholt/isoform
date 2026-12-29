// @node tread_plate
// @name Tread Plate
// @category Patterns
// @tags checker plate, diamond plate, floor, anti-slip, step, industrial
// @order 90
// @relief strength=0.8 detail=0.6
// @param size float length 10 min=1 max=300 label="Size"
// @param edge float length 0.6 min=0.05 max=10 step=0.05 label="Edge width"
// @param wrap float count 0 choices=Top|Front|Side|Round label="Laid out"
// @param radius float length 10 min=0.1 max=1000 label="Radius (round)"

// Raised lens-shaped lugs in alternating directions, as on steel floors and steps.

float pattern(SurfaceInfo info)
{
   vec3 q = reliefLayout(info.local, wrap, radius, size);
   float cell = 0.5 * size;
   vec2 number = floor(q.xy / cell);
   vec2 p = 0.7071068 * (q.xy - cell * (number + 0.5));
   vec2 turned = mod(number.x + number.y, 2.0) < 0.5 ? vec2(p.x + p.y, p.x - p.y) : vec2(p.x - p.y, p.x + p.y);
   // the lens is where two circles overlap
   float half_length = 0.62 * cell;
   float half_width = 0.19 * cell;
   float circle = 0.5 * (half_length * half_length + half_width * half_width) / half_width;
   float d = length(vec2(turned.x, abs(turned.y) + circle - half_width)) - circle;
   return q.z * clamp(-d / edge, 0.0, 1.0);
}
