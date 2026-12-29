// @node cooling_fan
// @name Cooling Fan
// @category Electrics
// @tags ventilator, blower, computer, PC, case, rotor, blades, propeller, air
// @order 2705
// @param size float count 2 choices=40mm|60mm|80mm|92mm|120mm|140mm label="Size"
// @param thickness float length 25 min=5 max=60 label="Thickness"
// @param blades float count 7 min=3 max=13 label="Blades"
// @param piece float count 0 choices=Whole|Frame|Rotor label="Show"
float sdf(vec3 p)
{
   // stands on z = 0 with the motor's struts at the bottom. Show the frame and the rotor as two objects to spin the rotor
   vec3 f = machineFan(size);
   float half_size = 0.5 * f.x;
   float opening = 0.955 * half_size;
   float hub = 0.4 * half_size;
   float r = length(p.xy);
   float d = 1e6;
   if (piece < 1.5)
   {
      float plate = machineHoledSquare(p.xy, half_size, half_size - 0.5 * f.y, opening, 0.5 * f.z, 0.5 * f.y);
      d = metricIntersect(plate, abs(p.z - 0.5 * thickness) - 0.5 * thickness);
      d = min(d, metricIntersect(r - hub, abs(p.z - 0.05 * thickness) - 0.05 * thickness));
      vec2 a = abs(p.xy);
      vec2 q = 0.7071068 * vec2(a.x + a.y, a.y - a.x);
      float reach = 0.5 * (1.03 * opening - 0.8 * hub);
      vec3 strut = vec3(q.x - 0.8 * hub - reach, q.y, p.z - 0.05 * thickness);
      d = min(d, machineBox(strut, vec3(reach, 0.035 * half_size, 0.045 * thickness)));
   }
   if (piece < 0.5 || piece > 1.5)
   {
      float low = 0.14 * thickness;
      float high = 0.95 * thickness;
      float edge = min(0.08 * hub, 0.2 * (high - low));
      vec2 q = vec2(r, p.z);
      vec4 s = machineFrom(q, vec2(-half_size, low));
      s = machineTo(s, q, vec2(hub, low));
      s = machineTo(s, q, vec2(hub, high - edge));
      s = machineTo(s, q, vec2(hub - edge, high));
      s = machineTo(s, q, vec2(0.72 * hub, high));
      s = machineTo(s, q, vec2(0.68 * hub, high - 0.4 * edge));
      s = machineTo(s, q, vec2(-half_size, high - 0.4 * edge));
      s = machineTo(s, q, vec2(-half_size, low));
      d = min(d, machineDistance(s));
      // each blade is a strip of a screw surface that leans forward towards its tip
      float count = floor(blades + 0.5);
      float tip = 0.97 * opening;
      float tall = 0.7 * thickness;
      float level = p.z - 0.53 * thickness;
      float twist = min(5.02654824574 / (count * tall), 4.0 / tip);
      float lean = 0.3 / (tip - hub);
      float slope = sqrt(1.2 + r * r * (twist * twist + lean * lean));
      float angle = machineSector(atan(p.y, p.x) - twist * level - lean * (r - hub), count);
      float blade = abs(angle) * r / slope - 0.015 * half_size;
      blade = max(max(blade, abs(level) - 0.5 * tall), max(r - tip, 0.92 * hub - r));
      d = min(d, blade);
   }
   return d;
}
