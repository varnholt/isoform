// @node round_connector
// @name Round Connector
// @category Electrics
// @tags plug, socket, circular, aviation, pins, DIN, XLR, jack, cable, panel
// @order 2670
// @param diameter float length 16 min=4 max=120 label="Shell diameter"
// @param pins float count 4 min=1 max=12 label="Contacts"
// @param gender float count 0 choices=Pins|Sockets label="Type"
// @param size float count 2 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Screw"
// @param piece float count 0 choices=Whole|Shell|Insert label="Show"
// @param shell_length float length 0 min=0 max=300 zero=standard label="Shell length"
// @param contact_width float length 0 min=0 max=300 zero=standard label="Contact width"
// @param solder_length float length 0 min=0 max=300 zero=standard label="Solder pins"
float sdf(vec3 p)
{
   // the panel's front is z = 0: a square flange lies on it, the solder pins are behind. Show the shell and the insert
   // with its contacts as two objects to give them different materials
   float shell = 0.5 * diameter;
   float hole = min(metricHoleRadius(size, 1.0), 0.35 * shell);
   float half_size = max(0.7071068 * (shell + hole) + 2.0 * hole + 0.06 * shell, 1.15 * shell);
   float flange = 0.16 * shell;
   float face = 0.42 * shell;
   float front = metricOwn(shell_length, 1.25 * shell, shell, 20.0 * shell);
   float back = -0.8 * shell;
   float body = 0.88 * shell;
   float edge = 0.05 * shell;
   float inside = 0.8 * shell;
   float far = 4.0 * shell;
   vec2 q = vec2(length(p.xy), p.z);
   float d = 1e6;
   if (piece < 1.5)
   {
      vec4 s = machineFrom(q, vec2(-far, back));
      s = machineTo(s, q, vec2(body - edge, back));
      s = machineTo(s, q, vec2(body, back + edge));
      s = machineTo(s, q, vec2(body, flange));
      s = machineTo(s, q, vec2(shell, flange));
      float pitch = 0.25 * (front - 0.1 * shell - face);
      for (int i = 0; i < 4; ++i)
      {
         float low = face + pitch * float(i);
         s = machineTo(s, q, vec2(shell, low));
         s = machineTo(s, q, vec2(0.93 * shell, low + 0.25 * pitch));
         s = machineTo(s, q, vec2(0.93 * shell, low + 0.5 * pitch));
         s = machineTo(s, q, vec2(shell, low + 0.75 * pitch));
      }
      s = machineTo(s, q, vec2(shell, front - edge));
      s = machineTo(s, q, vec2(shell - edge, front));
      s = machineTo(s, q, vec2(inside + edge, front));
      s = machineTo(s, q, vec2(inside, front - edge));
      s = machineTo(s, q, vec2(inside, flange));
      s = machineTo(s, q, vec2(-far, flange));
      s = machineTo(s, q, vec2(-far, back));
      float plate = machineHoledSquare(p.xy, half_size, hole, 0.92 * shell, hole, half_size - 1.5 * hole);
      d = min(machineDistance(s), metricIntersect(plate, abs(p.z - 0.5 * flange) - 0.5 * flange));
      float key = 0.5 * (front - 0.1 * shell - flange);
      d = min(d, machineBox(p - vec3(0.0, inside - 0.03 * shell, flange + key), vec3(0.08 * shell, 0.05 * shell, key)));
   }
   if (piece < 0.5 || piece > 1.5)
   {
      d = min(d, machineStud(p, 0.78 * shell, flange, face, edge));
      float count = floor(pins + 0.5);
      bool centre = count < 1.5 || count > 5.5;
      float around = centre ? count - 1.0 : count;
      float circle = 0.5 * shell;
      float spacing = around > 1.5 ? 2.0 * circle * sin(3.14159265359 / around) : shell;
      float pin = 0.5 * metricOwn(contact_width, 2.0 * min(0.11 * shell, 0.24 * spacing), 0.04 * shell, 2.0 * min(0.14 * shell, 0.28 * spacing));
      float end = back - metricOwn(solder_length, 0.4 * shell, 0.05 * shell, 20.0 * shell);
      // the nearest contact: on the circle or in the middle
      vec3 c = p;
      if (around > 0.5)
      {
         float angle = machineSector(atan(p.y, p.x) - 1.57079632679 - 3.14159265359 / around, around);
         c = vec3(q.x * cos(angle) - circle, q.x * sin(angle), p.z);
         if (centre && q.x < length(vec2(c.x, c.y))) c = p;
      }
      float top = gender > 0.5 ? 0.5 * (flange + face) : front - 0.3 * shell;
      d = min(d, machineStud(c, pin, end, top, 0.4 * pin));
      if (gender > 0.5)
      {
         float r = length(vec2(c.x, c.y));
         float tube = machineStud(c, 1.7 * pin, face - edge, front - 0.4 * shell, 0.3 * pin);
         d = min(d, max(tube, min(pin - r, p.z - face - edge)));
      }
   }
   return d;
}
