// @node compression_spring
// @name Compression Spring
// @category Turning
// @tags coil, helical, wire, pressure, shock absorber, closed ends, DIN 2098
// @order 2440
// @param diameter float length 12 min=1 max=300 label="Outer diameter"
// @param wire_diameter float length 1.5 min=0.1 max=50 label="Wire"
// @param shaft_length float length 30 min=1 max=500 label="Length"
// @param turns float count 6 min=1 max=60 label="Active turns"
float sdf(vec3 p)
{
   // stands on z = 0; one closed turn lies at each end, the wire's ends are round
   float wire = 0.5 * min(wire_diameter, 0.45 * diameter);
   float coil = 0.5 * diameter - wire;
   float count = max(floor(turns + 0.5), 1.0);
   float closed = 2.0 * wire * 1.02;  // rise of a closed turn: the wires just do not touch
   float pitch = max((shaft_length - 2.0 * wire - 2.0 * closed) / count, closed);
   float all = count + 2.0;
   float r = length(p.xy);
   float around = atan(p.y, p.x) / 6.28318530718;
   around -= floor(around);
   float z = p.z - wire;
   // the turn whose height is nearest, counted from the lower end
   float turn = z < closed ? z / closed : 1.0 + (z - closed) / pitch;
   turn = turn > count + 1.0 ? count + 1.0 + (z - closed - count * pitch) / closed : turn;
   float below = floor(turn - around) + around;
   float d = 1e6;
   for (int i = -1; i < 3; ++i)
   {
      float t = below + float(i);
      float inside = clamp(t, 0.0, all);
      float height = closed * (min(inside, 1.0) + max(inside - count - 1.0, 0.0)) + pitch * clamp(inside - 1.0, 0.0, count);
      float angle = 6.28318530718 * inside;
      // measured across the wire: the height shrinks by the cosine of the lead
      bool winding = inside > 1.0 && inside < count + 1.0;
      float lead = (winding ? pitch : closed) / (6.28318530718 * coil);
      vec3 centre = vec3(coil * cos(angle), coil * sin(angle), height);
      float across = t == inside ? length(vec2(r - coil, (z - height) / sqrt(1.0 + lead * lead)))
                                 : length(vec3(p.x, p.y, z) - centre);
      d = min(d, across - wire);
   }
   d = max(d, abs(r - coil) - wire);
   float steep = pitch / (6.28318530718 * max(r, 0.5 * coil));
   return d / sqrt(1.0 + steep * steep);
}
