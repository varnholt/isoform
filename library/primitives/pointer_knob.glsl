// @node pointer_knob
// @name Pointer Knob
// @category Controls
// @tags rotary, selector, dial, chicken head, bar, switch, oven, measuring
// @order 2610
// @param diameter float length 24 min=4 max=200 label="Diameter"
// @param height float length 15 min=2 max=200 label="Height"
// @param bore_diameter float length 6 min=0 max=100 label="Shaft hole"
// @param base_height float length 0 min=0 max=300 zero=standard label="Base height"
// @param grip_width float length 0 min=0 max=300 zero=standard label="Grip width"
// @param tip_width float length 0 min=0 max=300 zero=standard label="Tip width"
float sdf(vec3 p)
{
   // stands on z = 0; the grip narrows towards the front, where it points
   float outer = 0.5 * diameter;
   float edge = 0.045 * outer;
   float foot = metricOwn(base_height, 0.24 * height, min(0.24 * height, max(0.05 * height, 2.3 * edge)), 0.6 * height);
   float large = 0.5 * metricOwn(grip_width, 0.84 * outer, 0.3 * outer, 1.08 * outer);
   float small = 0.5 * metricOwn(tip_width, 0.24 * outer, 0.2 * outer, min(0.7 * outer, 2.0 * large));
   float reach = 1.12 * outer - small;  // between the middles of the grip's round ends
   vec2 q = vec2(length(p.xy), p.z);
   float far = 2.0 * outer;
   vec4 s = machineFrom(q, vec2(-far, foot));
   s = machineTo(s, q, vec2(0.86 * outer, foot));
   s = machineTo(s, q, vec2(outer, 0.45 * foot));
   s = machineTo(s, q, vec2(outer, edge));
   s = machineTo(s, q, vec2(outer - edge, 0.0));
   s = machineTo(s, q, vec2(-far, 0.0));
   s = machineTo(s, q, vec2(-far, foot));
   // the grip: a drop from the back to the front with sloping sides
   float side = machineDrop(vec2(0.3 * outer - p.y, p.x), large, small, reach);
   float lean = min(0.05, 0.045 * outer / (height - foot));
   float grip = max((side + lean * (p.z - foot)) / sqrt(1.0 + lean * lean), p.z - height);
   grip = max(grip, 0.7071068 * (side + lean * (p.z - foot) + p.z - height + edge));
   grip = max(grip, 0.5 * foot - p.z);
   float body = min(machineDistance(s), grip);
   if (bore_diameter > 0.0)
   {
      // the grip keeps a wall round the hole
      float beside = large - 0.3 * outer * (large - small) / reach;
      float bore = min(0.5 * bore_diameter, min(0.25 * outer, beside - 0.07 * outer));
      float hole = max(q.x - bore, p.z - 0.7 * height);
      hole = min(hole, 0.7071068 * (q.x - bore - 0.5 * edge + p.z));
      body = max(body, -hole);
   }
   return body;
}
