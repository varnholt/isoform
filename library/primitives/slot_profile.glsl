// @node slot_profile
// @name T-Slot Profile
// @category Structure
// @tags aluminium extrusion, 2020, 3030, 4040, v-slot, frame, rail, machine, printer
// @order 2770
// @param size float count 0 choices=20x20|30x30|40x40 label="Size"
// @param beam_length float length 60 min=1 max=3000 label="Length"
// @param slot_width float length 0 min=0 max=300 zero=standard label="Slot width"
// @param lip_thickness float length 0 min=0 max=300 zero=standard label="Lip thickness"
// @param bore_diameter float length 0 min=0 max=300 zero=standard label="Bore"
float sdf(vec3 p)
{
   // stands on z = 0; the bore takes a thread, M5 in the small one and M8 in the others
   float a = size < 0.5 ? 10.0 : (size < 1.5 ? 15.0 : 20.0);
   float cavity = size < 0.5 ? 5.7 : (size < 1.5 ? 8.25 : 10.0);
   float wall = 0.106 * a;
   float slot = 0.5 * metricOwn(slot_width, size < 0.5 ? 6.2 : 8.2, 0.1 * a, 1.9 * cavity);
   float inner = a - metricOwn(lip_thickness, size < 0.5 ? 1.8 : (size < 1.5 ? 2.2 : 4.5), 0.14 * a, 0.95 * a - cavity - wall);
   float bore = 0.5 * metricOwn(bore_diameter, size < 0.5 ? 4.2 : 6.8, 0.1 * a, 0.68 * a);
   float core = 0.4 * a;
   vec2 q = abs(vec2(p.x, p.y));
   if (q.x > q.y) q = vec2(q.y, q.x);
   // half of a groove, open at the outside
   vec4 s = machineFrom(q, vec2(-a, core));
   s = machineTo(s, q, vec2(core - wall, core));
   s = machineTo(s, q, vec2(cavity, cavity + wall));
   s = machineTo(s, q, vec2(cavity, inner));
   s = machineTo(s, q, vec2(slot, inner));
   s = machineTo(s, q, vec2(slot, 2.0 * a));
   s = machineTo(s, q, vec2(-a, 2.0 * a));
   s = machineTo(s, q, vec2(-a, core));
   float d = max(machineRectangle(q, vec2(a), 0.15 * a), -machineDistance(s));
   d = max(d, bore - length(q));
   return metricIntersect(d, abs(p.z - 0.5 * beam_length) - 0.5 * beam_length);
}
