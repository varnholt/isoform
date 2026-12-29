// @node shaft_collar
// @name Shaft Collar
// @category Turning
// @tags set collar, stop ring, lock ring, axle, DIN 705
// @retired
// @order 2430
// @param shaft float count 2 choices=5mm|6mm|8mm|10mm|12mm label="Shaft"
float sdf(vec3 p)
{
   // stands on z = 0; the hole for the set screw is at the front, as wide as the screw's thread
   vec3 size = machineCollar(shaft);
   float bore = 0.5 * machineCollarBore(shaft);
   float outer = 0.5 * size.x;
   float edge = 0.05 * size.y;
   vec2 q = vec2(length(p.xy), abs(p.z - 0.5 * size.y));
   float side = max(bore - q.x, q.x - outer);
   float level = q.y - 0.5 * size.y;
   float ring = max(metricIntersect(side, level), 0.7071068 * (side + level + edge));
   float hole = max(length(vec2(p.x, p.z - 0.5 * size.y)) - 0.5 * size.z, p.y);
   return max(ring, -hole);
}
