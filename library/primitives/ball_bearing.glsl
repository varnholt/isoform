// @node ball_bearing
// @name Ball Bearing
// @category Turning
// @tags roller, race, 608, 623, 624, 625, 626, 6000, 6001, 6002, 6200, 6202, skate, printer, DIN 625
// @order 2400
// @param bearing float count 4 choices=623|624|625|626|608|6000|6001|6002|6200|6202 label="Type"
// @param shield float count 0 choices=Open|Shielded label="Sides"
// @param bore float length 0 min=0 max=300 zero=standard label="Bore"
// @param outside float length 0 min=0 max=300 zero=standard label="Outside"
// @param width float length 0 min=0 max=300 zero=standard label="Width"
float sdf(vec3 p)
{
   // stands on z = 0; bore, outside diameter and width after ISO 15, the inside is a drawing of the usual shape
   vec3 size = machineBearing(bearing);
   size.y = metricOwn(outside, size.y, 1.0, 300.0);
   size.x = metricOwn(bore, size.x, 0.1 * size.y, 0.9 * size.y);
   size.z = metricOwn(width, size.z, 0.33 * (size.y - size.x), 300.0);
   float gap = 0.5 * (size.y - size.x);
   float middle = 0.25 * (size.x + size.y);
   float high = 0.5 * size.z;
   float edge = 0.07 * gap;
   float inner = middle - 0.17 * gap;
   float outer = middle + 0.17 * gap;
   vec2 q = vec2(length(p.xy), abs(p.z - high));
   float deep = -size.z;
   if (shield > 0.5)
   {
      float slot = high - 0.25 * size.z;
      float plate = high - 0.05 * size.z;
      vec4 s = machineFrom(q, vec2(0.5 * size.x, deep));
      s = machineTo(s, q, vec2(0.5 * size.x, high - edge));
      s = machineTo(s, q, vec2(0.5 * size.x + edge, high));
      s = machineTo(s, q, vec2(inner, high));
      s = machineTo(s, q, vec2(inner, slot));
      s = machineTo(s, q, vec2(inner + 0.05 * gap, slot));
      s = machineTo(s, q, vec2(inner + 0.05 * gap, plate));
      s = machineTo(s, q, vec2(outer, plate));
      s = machineTo(s, q, vec2(outer + 0.05 * gap, high));
      s = machineTo(s, q, vec2(0.5 * size.y - edge, high));
      s = machineTo(s, q, vec2(0.5 * size.y, high - edge));
      s = machineTo(s, q, vec2(0.5 * size.y, deep));
      s = machineTo(s, q, vec2(0.5 * size.x, deep));
      return machineDistance(s);
   }
   float ball = 0.3 * gap;
   float level = q.y - high;
   float rings = min(metricIntersect(abs(q.x - 0.5 * (0.5 * size.x + inner)) - 0.5 * (inner - 0.5 * size.x), level),
                     metricIntersect(abs(q.x - 0.5 * (0.5 * size.y + outer)) - 0.5 * (0.5 * size.y - outer), level));
   rings = max(rings, 0.7071068 * (max(0.5 * size.x - q.x, q.x - 0.5 * size.y) + level + edge));
   rings = max(rings, 1.04 * ball - length(q - vec2(middle, 0.0)));
   float sector = 6.28318530718 / floor(6.28318530718 * middle / (2.9 * ball));
   float around = atan(p.y, p.x);
   around -= sector * floor(around / sector + 0.5);
   vec3 b = vec3(q.x * cos(around) - middle, q.x * sin(around), q.y);
   return min(rings, length(b) - ball);
}
