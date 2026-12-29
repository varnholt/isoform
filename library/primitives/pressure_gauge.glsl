// @node pressure_gauge
// @name Pressure Gauge
// @category Pipes
// @tags manometer, dial, meter, instrument, steam, bar, psi, cockpit, needle
// @order 2860
// @param diameter float length 50 min=5 max=500 label="Diameter"
// @param thickness float length 22 min=2 max=200 label="Depth"
// @param stem_length float length 20 min=2 max=200 label="Stem"
// @param reading float angle -40 min=-135 max=135 label="Needle"
// @param piece float count 0 choices=Whole|Case|Dial label="Show"
float sdf(vec3 p)
{
   // the back lies on z = 0, the dial looks up along z and the stem points along -y. Show the case and the dial's marks
   // and needle as two objects to give them different colours
   float outer = 0.5 * diameter;
   float edge = min(0.04 * outer, 0.1 * thickness);
   float inside = 0.86 * outer;
   float face = thickness - min(0.16 * outer, 0.4 * thickness);
   float far = 4.0 * outer;
   vec2 q = vec2(length(p.xy), p.z);
   float d = 1e6;
   if (piece < 1.5)
   {
      float body = 0.94 * outer;
      vec4 s = machineFrom(q, vec2(-far, 0.0));
      s = machineTo(s, q, vec2(body - 2.0 * edge, 0.0));
      s = machineTo(s, q, vec2(body, 2.0 * edge));
      s = machineTo(s, q, vec2(body, 0.55 * thickness));
      s = machineTo(s, q, vec2(outer, 0.55 * thickness));
      s = machineTo(s, q, vec2(outer, thickness - edge));
      s = machineTo(s, q, vec2(outer - edge, thickness));
      s = machineTo(s, q, vec2(inside + edge, thickness));
      s = machineTo(s, q, vec2(inside, thickness - edge));
      s = machineTo(s, q, vec2(inside, face));
      s = machineTo(s, q, vec2(-far, face));
      s = machineTo(s, q, vec2(-far, 0.0));
      d = machineDistance(s);
      float stem = min(0.17 * outer, 0.3 * thickness);
      vec3 l = vec3(p.x, p.z - 0.45 * thickness, -p.y);
      d = min(d, machineStud(l, stem, 0.9 * outer, outer + stem_length, 0.3 * stem));
      d = min(d, machineNut(l, 0.0, 2.6 * stem, outer + 0.1 * stem_length, outer + 0.45 * stem_length));
   }
   if (piece < 0.5 || piece > 1.5)
   {
      float lift = 0.02 * outer;
      float around = atan(p.x, p.y);
      float mark = around - 0.471238898 * clamp(floor(around / 0.471238898 + 0.5), -5.0, 5.0);
      vec3 m = vec3(q.x * sin(mark), q.x * cos(mark) - 0.72 * outer, p.z - face);
      d = min(d, machineBox(m, vec3(0.018 * outer, 0.07 * outer, lift)));
      float level = face + 0.055 * outer;
      vec3 n = vec3(p.x * cos(reading) - p.y * sin(reading), p.x * sin(reading) + p.y * cos(reading) - 0.2 * outer, p.z - level);
      d = min(d, machineBox(n, vec3(0.022 * outer, 0.38 * outer, 0.5 * lift)));
      d = min(d, machineCone(p, 0.08 * outer, 0.056 * outer, face - lift, level + lift, level + 1.8 * lift));
   }
   return d;
}
