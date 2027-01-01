// @node indicator_lamp
// @name Indicator Lamp
// @category Controls
// @tags LED, light, pilot lamp, signal, status, warning, panel, lens
// @order 2650
// @param size float count 2 choices=6mm|8mm|10mm|12mm|16mm|22mm label="Panel hole"
// @param lens float count 0 choices=Domed|Tall|Flat label="Lens"
// @param piece float count 0 choices=Whole|Housing|Lens label="Show"
// @param panel float length 2 min=0.5 max=10 label="Panel thickness"
// @param bezel_width float length 0 min=0 max=300 zero=standard label="Bezel width"
// @param lens_height float length 0 min=0 max=300 zero=standard label="Lens height"
// @param body_depth float length 0 min=0 max=300 zero=standard label="Body depth"
// @param lead_length float length 0 min=0 max=300 zero=standard label="Lead length"
float sdf(vec3 p)
{
   // the panel's front is z = 0: the bezel lies on it, the body, its nut and two leads are behind. Show the housing and
   // the lens as two objects to light the lens
   int i = int(size + 0.5);
   float hole = i <= 0 ? 3.0 : (i <= 1 ? 4.0 : (i <= 2 ? 5.0 : (i <= 3 ? 6.0 : (i <= 4 ? 8.0 : 11.0))));
   float body = 0.96 * hole;
   float edge = 0.06 * hole;
   float bezel = 0.5 * metricOwn(bezel_width, 2.7 * hole, 2.2 * hole, 6.0 * hole);
   float back = -metricOwn(body_depth, 2.2 * hole, min(2.2 * hole, panel + 0.5 * hole), 20.0 * hole);
   float end = back - 0.3 * hole;
   float far = 3.0 * hole;
   vec2 q = vec2(length(p.xy), p.z);
   float d = 1e6;
   if (piece < 1.5)
   {
      vec4 s = machineFrom(q, vec2(-far, end));
      s = machineTo(s, q, vec2(0.7 * hole, end));
      s = machineTo(s, q, vec2(0.7 * hole, back));
      s = machineTo(s, q, vec2(body - edge, back));
      s = machineTo(s, q, vec2(body, back + edge));
      s = machineTo(s, q, vec2(body, 0.0));
      s = machineTo(s, q, vec2(bezel, 0.0));
      s = machineTo(s, q, vec2(bezel, 0.14 * hole));
      s = machineTo(s, q, vec2(1.02 * hole, 0.48 * hole));
      s = machineTo(s, q, vec2(0.9 * hole, 0.48 * hole));
      s = machineTo(s, q, vec2(0.84 * hole, 0.42 * hole));
      s = machineTo(s, q, vec2(0.84 * hole, 0.1 * hole));
      s = machineTo(s, q, vec2(-far, 0.1 * hole));
      s = machineTo(s, q, vec2(-far, end));
      d = min(machineDistance(s), machineNut(p, hole, 2.3 * hole, -panel - 0.4 * hole, -panel));
      float lead = length(vec2(abs(p.x) - 0.36 * hole, p.y)) - 0.11 * hole;
      float reach = 0.5 * (metricOwn(lead_length, 1.1 * hole, 0.1 * hole, 40.0 * hole) + 0.1 * hole);
      d = min(d, metricIntersect(lead, abs(p.z - end - 0.1 * hole + reach) - reach));
   }
   if (piece < 0.5 || piece > 1.5)
   {
      float stem = 0.8 * hole;
      vec4 s = machineFrom(q, vec2(-far, -0.1 * hole));
      s = machineTo(s, q, vec2(stem, -0.1 * hole));
      if (lens > 1.5)
      {
         float top = metricOwn(lens_height, 0.62 * hole, 0.55 * hole, 20.0 * hole);
         s = machineTo(s, q, vec2(stem, top - 0.07 * hole));
         s = machineTo(s, q, vec2(stem - 0.07 * hole, top));
         s = machineTo(s, q, vec2(-far, top));
         s = machineTo(s, q, vec2(-far, -0.1 * hole));
         d = min(d, machineDistance(s));
      }
      else
      {
         bool tall = lens > 0.5;
         float ball = (tall ? 1.0 : 0.84) * hole;
         float rise = ball - sqrt(ball * ball - stem * stem);  // height of the dome
         float shoulder = metricOwn(lens_height, (tall ? 1.45 : 0.55) * hole + rise, (tall ? 1.3 : 0.5) * hole + rise, 20.0 * hole) - rise;
         float middle = shoulder - sqrt(ball * ball - stem * stem);
         if (tall)
         {
            for (int k = 0; k < 3; ++k)
            {
               float low = (0.6 + 0.26 * float(k)) * hole;
               s = machineTo(s, q, vec2(stem, low));
               s = machineTo(s, q, vec2(stem - 0.07 * hole, low + 0.08 * hole));
               s = machineTo(s, q, vec2(stem, low + 0.16 * hole));
            }
         }
         s = machineTo(s, q, vec2(stem, shoulder + 2.0 * ball));
         s = machineTo(s, q, vec2(-far, shoulder + 2.0 * ball));
         s = machineTo(s, q, vec2(-far, -0.1 * hole));
         float dome = length(vec2(q.x, max(q.y - middle, 0.0))) - ball;
         d = min(d, max(machineDistance(s), p.z > middle ? dome : -1e6));
      }
   }
   return d;
}
