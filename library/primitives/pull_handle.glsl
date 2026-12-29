// @node pull_handle
// @name Pull Handle
// @category Structure
// @tags grab handle, bar, drawer, door, rack, carry
// @order 2760
// @param spacing float length 96 min=10 max=1000 label="Hole spacing"
// @param height float length 35 min=5 max=300 label="Height"
// @param bar float length 10 min=1 max=60 label="Bar diameter"
// @param foot float length 18 min=0 max=100 label="Foot diameter"
// @param size float count 4 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Screw"
float sdf(vec3 p)
{
   // stands on z = 0 along x; screws come from below into both feet
   float r = 0.5 * min(bar, 0.4 * min(height, spacing));
   float top = height - r;
   float bend = min(3.0 * r, 0.45 * min(top, spacing));
   float straight = top - bend;
   float hole = min(0.42 * metricDiameter(size), 0.6 * r);
   float depth = min(5.0 * hole, 0.8 * straight);
   float wide = max(0.5 * foot, 1.15 * r);
   float low = min(0.7 * r, 0.6 * straight);
   float edge = 0.15 * low;
   vec3 q = vec3(abs(p.x) - 0.5 * spacing, p.y, p.z);
   vec2 c = vec2(q.x + bend, q.z - straight);
   float line = c.y < 0.0 ? abs(q.x) : (c.x < 0.0 ? abs(c.y - bend) : abs(length(c) - bend));
   if (c.y < 0.0) line = min(line, length(vec2(min(-c.x, 0.0), c.y - bend)));
   float d = metricIntersect(length(vec2(line, q.y)) - r, -p.z);
   float axis = length(vec2(q.x, q.y));
   float level = abs(p.z - 0.5 * low) - 0.5 * low;
   d = min(d, max(metricIntersect(axis - wide, level), 0.7071068 * (axis - wide + level + edge)));
   return max(d, min(hole - axis, depth - p.z));
}
