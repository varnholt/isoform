// @node box_section
// @name Box Section
// @category Structure
// @tags square tube, rectangular tube, hollow section, steel, frame, chassis
// @retired
// @order 2790
// @param width float length 40 min=2 max=1000 label="Width"
// @param depth float length 40 min=2 max=1000 label="Depth"
// @param wall float length 3 min=0.2 max=100 label="Wall"
// @param corner float length 6 min=0 max=200 label="Corner radius"
// @param beam_length float length 100 min=1 max=10000 label="Length"
float sdf(vec3 p)
{
   vec2 half_size = 0.5 * vec2(width, depth);
   float least = min(half_size.x, half_size.y);
   float t = min(wall, 0.6 * least);
   float side = machineRectangle(vec2(p.x, p.y), half_size, clamp(corner, 1.25 * t, 0.9 * least));
   return metricIntersect(max(side, -side - t), abs(p.z - 0.5 * beam_length) - 0.5 * beam_length);
}
