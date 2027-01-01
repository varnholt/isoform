// @node knurled_knob
// @name Knurled Knob
// @category Controls
// @tags rotary, volume, dial, potentiometer, encoder, grip, amplifier, audio
// @order 2600
// @param diameter float length 20 min=4 max=200 label="Diameter"
// @param height float length 16 min=2 max=200 label="Height"
// @param ridges float count 36 min=12 max=90 label="Ridges"
// @param bore_diameter float length 6 min=0 max=100 label="Shaft hole"
// @param ridge_depth float length 0 min=0 max=300 zero=standard label="Ridge depth"
float sdf(vec3 p)
{
   // stands on z = 0; a plain foot, a knurled grip and a dished top. The number of ridges is a multiple of three
   float outer = 0.5 * diameter;
   float count = 3.0 * floor(ridges / 3.0 + 0.5);
   float deepest = min(2.0 * outer / count, 0.08 * outer);
   float depth = metricOwn(ridge_depth, min(1.2 * outer / count, 0.06 * outer), 0.005 * outer, deepest);
   float core = outer - 1.6 * depth;
   float low = 0.16 * height;
   float high = 0.94 * height;
   float edge = 0.04 * outer;
   vec2 q = vec2(length(p.xy), p.z);
   float far = 2.0 * outer;
   vec4 s = machineFrom(q, vec2(-far, height - 0.05 * outer));
   s = machineTo(s, q, vec2(0.7 * outer, height - 0.05 * outer));
   s = machineTo(s, q, vec2(0.76 * outer, height));
   s = machineTo(s, q, vec2(core - 2.0 * edge, height));
   s = machineTo(s, q, vec2(core, high));
   s = machineTo(s, q, vec2(core, low));
   s = machineTo(s, q, vec2(outer, low - edge));
   s = machineTo(s, q, vec2(outer, edge));
   s = machineTo(s, q, vec2(outer - edge, 0.0));
   if (bore_diameter > 0.0)
   {
      float bore = min(0.5 * bore_diameter, 0.65 * outer);
      s = machineTo(s, q, vec2(bore + edge, 0.0));
      s = machineTo(s, q, vec2(bore, edge));
      s = machineTo(s, q, vec2(bore, 0.7 * height));
      s = machineTo(s, q, vec2(-far, 0.7 * height));
   }
   else
   {
      s = machineTo(s, q, vec2(-far, 0.0));
   }
   s = machineTo(s, q, vec2(-far, height - 0.05 * outer));
   float level = abs(p.z - 0.5 * (low + high)) - 0.5 * (high - low);
   float grip = max(metricKnurl(p, outer, depth, count, 0.0), level);
   grip = max(max(grip, 0.7071068 * (q.x - core + level)), core - 0.5 * edge - q.x);
   return min(machineDistance(s), grip);
}
