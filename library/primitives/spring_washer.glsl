// @node spring_washer
// @name Spring Washer
// @category Fasteners
// @tags split, lock washer, helical, grower, DIN 127
// @order 2145
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
float springSection(vec3 p, float size, float turn)
{
   float thick = metricSpringThickness(size);
   float inner = 0.5 * metricSpringHole(size);
   float outer = 0.5 * metricSpringDiameter(size);
   float side = abs(length(p.xy) - 0.5 * (inner + outer)) - 0.5 * (outer - inner);
   float level = abs(p.z - thick * (turn + 0.5)) - 0.5 * thick;
   float lead = thick / (6.28318530718 * inner);
   return max(metricIntersect(side, level), 0.7071068 * (side + level + 0.12 * thick)) / sqrt(1.0 + lead * lead);
}

float sdf(vec3 p)
{
   // lies on z = 0; one turn of a square bar whose end stands one thickness above its start
   p = vec3(-p.y, p.x, p.z);  // the slit is at the front
   float thick = metricSpringThickness(size);
   float slit = 0.2 * thick;  // half of its width
   float around = atan(p.y, p.x) / 6.28318530718;
   around -= floor(around);
   float own = max(springSection(p, size, around), slit - length(vec2(min(p.x, 0.0), p.y)));
   // the other end is just across the slit
   float other = around < 0.5 ? max(springSection(p, size, around + 1.0), p.y + slit)
                              : max(springSection(p, size, around - 1.0), slit - p.y);
   return min(own, other);
}
