// @node push_button
// @name Push Button
// @category Controls
// @tags switch, momentary, panel, emergency stop, start, vandal proof, indicator, lamp, LED, lens
// @order 2620
// @param size float count 1 choices=12mm|16mm|19mm|22mm label="Panel hole"
// @param cap float count 0 choices=Flat|Domed|Mushroom label="Cap"
// @param piece float count 0 choices=Whole|Housing|Cap label="Show"
// @param panel float length 2 min=0.5 max=10 label="Panel thickness"
float sdf(vec3 p)
{
   // the panel's front is z = 0: the bezel lies on it, the housing and its nut are behind. Show the housing and the cap
   // as two objects to give them different colours or to light the cap
   int i = int(size + 0.5);
   float hole = i <= 0 ? 6.0 : (i <= 1 ? 8.0 : (i <= 2 ? 9.5 : 11.0));
   float bezel = 1.17 * hole;
   float rim = 0.3 * hole;  // height of the bezel
   float open = 0.8 * hole;
   float edge = 0.05 * hole;
   float back = -2.0 * hole;
   vec2 q = vec2(length(p.xy), p.z);
   float far = 3.0 * hole;
   float d = 1e6;
   if (piece < 1.5)
   {
      vec4 s = machineFrom(q, vec2(-far, back - 0.35 * hole));
      s = machineTo(s, q, vec2(0.66 * hole, back - 0.35 * hole));
      s = machineTo(s, q, vec2(0.66 * hole, back));
      s = machineTo(s, q, vec2(0.96 * hole - edge, back));
      s = machineTo(s, q, vec2(0.96 * hole, back + edge));
      s = machineTo(s, q, vec2(0.96 * hole, 0.0));
      s = machineTo(s, q, vec2(bezel, 0.0));
      s = machineTo(s, q, vec2(bezel, rim - 3.0 * edge));
      s = machineTo(s, q, vec2(bezel - 1.5 * edge, rim));
      s = machineTo(s, q, vec2(open + edge, rim));
      s = machineTo(s, q, vec2(open, rim - edge));
      s = machineTo(s, q, vec2(open, 0.0));
      s = machineTo(s, q, vec2(-far, 0.0));
      s = machineTo(s, q, vec2(-far, back - 0.35 * hole));
      float nut_height = 0.36 * hole;
      float level = abs(p.z + panel + 0.5 * nut_height) - 0.5 * nut_height;
      float flats = 2.3 * hole;
      float nut = metricIntersect(metricHexagon(p.xy, flats), level);
      nut = max(max(nut, 0.5 * (q.x - 0.475 * flats) + 0.8660254 * level), hole - q.x);
      d = min(machineDistance(s), nut);
   }
   if (piece < 0.5 || piece > 1.5)
   {
      float stem = open - 0.05 * hole;
      vec4 s = machineFrom(q, vec2(-far, -0.1 * hole));
      s = machineTo(s, q, vec2(stem, -0.1 * hole));
      if (cap < 0.5)
      {
         s = machineTo(s, q, vec2(stem, rim + edge));
         s = machineTo(s, q, vec2(stem - edge, rim + 2.0 * edge));
         s = machineTo(s, q, vec2(0.62 * hole, rim + 2.0 * edge));
         s = machineTo(s, q, vec2(0.56 * hole, rim + edge));
         s = machineTo(s, q, vec2(-far, rim + edge));
         s = machineTo(s, q, vec2(-far, -0.1 * hole));
         d = min(d, machineDistance(s));
      }
      else
      {
         float wide = cap < 1.5 ? stem : 1.45 * hole;
         float low = cap < 1.5 ? rim : 0.95 * hole;  // where the dome begins
         float thick = cap < 1.5 ? 0.0 : 0.22 * hole;
         float ball = cap < 1.5 ? 1.1 * stem : 1.5 * wide;
         float middle = low + thick - sqrt(ball * ball - wide * wide);
         s = machineTo(s, q, vec2(stem, low));
         s = machineTo(s, q, vec2(wide, low));
         s = machineTo(s, q, vec2(wide, low + thick + 2.0 * ball));
         s = machineTo(s, q, vec2(-far, low + thick + 2.0 * ball));
         s = machineTo(s, q, vec2(-far, -0.1 * hole));
         float dome = length(vec2(q.x, max(q.y - middle, 0.0))) - ball;
         d = min(d, max(machineDistance(s), p.z > middle ? dome : -1e6));
      }
   }
   return d;
}
