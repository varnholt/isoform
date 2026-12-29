// @node sensor_dome
// @name Sensor Dome
// @category Panels
// @tags camera, radar, lidar, eye, turret, robot, sci-fi, greeble, security
// @order 2950
// @param diameter float length 50 min=4 max=1000 label="Diameter"
// @param bolts float count 8 min=3 max=24 label="Bolts"
// @param look float angle 40 min=0 max=60 label="Eye"
// @param piece float count 0 choices=Whole|Base|Dome label="Show"
float sdf(vec3 p)
{
   // stands on z = 0, the eye looks along -y. Show the base and the dome as two objects to give them different materials
   float outer = 0.5 * diameter;
   float edge = 0.03 * outer;
   float plate = 0.12 * outer;
   float collar = 0.76 * outer;
   float rim = 0.3 * outer;
   float ball = 0.68 * outer;
   float seat = ball + 0.01 * outer;
   float far = 4.0 * outer;
   vec2 q = vec2(length(p.xy), p.z);
   float d = 1e6;
   if (piece < 1.5)
   {
      vec4 s = machineFrom(q, vec2(-far, 0.0));
      s = machineTo(s, q, vec2(outer, 0.0));
      s = machineTo(s, q, vec2(outer, plate - edge));
      s = machineTo(s, q, vec2(outer - edge, plate));
      s = machineTo(s, q, vec2(collar, plate));
      s = machineTo(s, q, vec2(collar, rim - edge));
      s = machineTo(s, q, vec2(collar - edge, rim));
      s = machineTo(s, q, vec2(seat, rim));
      s = machineTo(s, q, vec2(seat, plate));
      s = machineTo(s, q, vec2(-far, plate));
      s = machineTo(s, q, vec2(-far, 0.0));
      d = min(machineDistance(s), machineBolts(p, floor(bolts + 0.5), 0.5 * (outer + collar), 0.2 * (outer - collar), plate));
   }
   if (piece < 0.5 || piece > 1.5)
   {
      float dome = length(vec3(p.x, p.y, max(p.z - rim, 0.0))) - ball;
      d = min(d, metricIntersect(dome, plate - p.z));
      float eye = 0.24 * outer;
      vec3 l = vec3(p.x, p.y * cos(look) + (p.z - rim) * sin(look), (p.z - rim) * cos(look) - p.y * sin(look));
      vec2 e = vec2(length(vec2(l.x, l.y)), l.z);
      vec4 s = machineFrom(e, vec2(-far, 0.5 * ball));
      s = machineTo(s, e, vec2(eye, 0.5 * ball));
      s = machineTo(s, e, vec2(eye, 1.06 * ball - edge));
      s = machineTo(s, e, vec2(eye - edge, 1.06 * ball));
      s = machineTo(s, e, vec2(0.8 * eye, 1.06 * ball));
      s = machineTo(s, e, vec2(0.55 * eye, 0.99 * ball));
      s = machineTo(s, e, vec2(-far, 0.99 * ball));
      s = machineTo(s, e, vec2(-far, 0.5 * ball));
      d = min(d, machineDistance(s));
   }
   return d;
}
