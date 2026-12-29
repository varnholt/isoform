// @node pipe_flange
// @name Pipe Flange
// @category Pipes
// @tags weld neck, bolt circle, coupling, fitting, plumbing, ring, industrial
// @order 2830
// @param pipe float length 22 min=1 max=1000 label="Pipe diameter"
// @param wall float length 2 min=0.1 max=100 label="Wall"
// @param diameter float length 64 min=3 max=2000 label="Diameter"
// @param thickness float length 6 min=0.3 max=200 label="Thickness"
// @param neck float length 16 min=0 max=500 label="Height"
// @param bolts float count 6 min=3 max=24 label="Bolts"
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Screw"
float sdf(vec3 p)
{
   // the sealing face lies on z = 0, the neck points up
   float inner = 0.5 * pipe;
   float bore = inner - min(wall, 0.6 * inner);
   float outer = max(0.5 * diameter, 1.5 * inner);
   float count = floor(bolts + 0.5);
   float edge = min(0.04 * (outer - inner), 0.2 * thickness);
   float foot = 0.15 * (outer - inner);
   float top = max(neck, thickness + 1.5 * foot);
   float circle = 0.5 * (inner + foot + outer - edge);
   float room = min(0.5 * (outer - edge - inner - foot), 3.14159265 * circle / count);
   float hole = min(metricHoleRadius(size, 1.0), 0.55 * room);
   float r = length(p.xy);
   vec2 q = vec2(r, p.z);
   vec4 s = machineFrom(q, vec2(bore, 0.0));
   s = machineTo(s, q, vec2(outer - edge, 0.0));
   s = machineTo(s, q, vec2(outer, edge));
   s = machineTo(s, q, vec2(outer, thickness - edge));
   s = machineTo(s, q, vec2(outer - edge, thickness));
   s = machineTo(s, q, vec2(inner + foot, thickness));
   s = machineTo(s, q, vec2(inner, thickness + foot));
   s = machineTo(s, q, vec2(inner, top));
   s = machineTo(s, q, vec2(bore, top));
   s = machineTo(s, q, vec2(bore, 0.0));
   float a = machineSector(atan(p.y, p.x), count);
   return max(machineDistance(s), hole - length(vec2(r * cos(a) - circle, r * sin(a))));
}
