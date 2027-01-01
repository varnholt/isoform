// @node usb_c_port
// @name USB-C Port
// @category Electrics
// @tags connector, socket, receptacle, charging, type C, jack, phone, data
// @order 2680
// @param depth float length 7.35 min=5 max=20 label="Depth"
// @param legs bool scalar 1 label="Solder legs"
// @param piece float count 0 choices=Whole|Shell|Tongue label="Show"
// @param leg_length float length 0 min=0 max=20 zero=standard label="Leg length"
float sdf(vec3 p)
{
   // the mouth is at z = 0, the port reaches back along -z. Show the shell and the tongue with its contacts as two objects
   // to give them different materials
   float back = -depth;
   float d = 1e6;
   if (piece < 1.5)
   {
      vec2 q = vec2(machineRectangle(p.xy, vec2(4.47, 1.58), 1.58), p.z);
      vec4 s = machineFrom(q, vec2(-20.0, back));
      s = machineTo(s, q, vec2(0.0, back));
      s = machineTo(s, q, vec2(0.0, -0.08));
      s = machineTo(s, q, vec2(-0.08, 0.0));
      s = machineTo(s, q, vec2(-0.22, 0.0));
      s = machineTo(s, q, vec2(-0.3, -0.08));
      s = machineTo(s, q, vec2(-0.3, back + 0.9));
      s = machineTo(s, q, vec2(-20.0, back + 0.9));
      s = machineTo(s, q, vec2(-20.0, back));
      d = machineDistance(s);
      if (legs != 0)
      {
         float z = min(abs(p.z + 1.6), abs(p.z - back - 1.2));
         float leg = 0.5 * (1.58 + metricOwn(leg_length, 1.42, 0.1, 20.0));  // the legs begin inside the shell's round side
         d = min(d, machineBox(vec3(abs(p.x) - 4.47, p.y + leg, z), vec3(0.12, leg, 0.5)));
      }
   }
   if (piece < 0.5 || piece > 1.5)
   {
      float outline = machineRectangle(p.xy, vec2(3.345, 0.35), 0.2);
      float level = max(p.z + 0.6, back + 0.8 - p.z);
      d = min(d, max(metricIntersect(outline, level), 0.7071068 * (outline + p.z + 0.72)));
      float low = back + 1.0;
      vec3 contact = vec3(machineRow(p.x, 12.0, 0.5), abs(p.y) - 0.35, p.z - 0.5 * (low - 1.1));
      d = min(d, machineBox(contact, vec3(0.13, 0.04, 0.5 * (-1.1 - low))));
   }
   return d;
}
