// @node flange_bushing
// @name Flanged Bushing
// @category Turning
// @tags sleeve, plain bearing, bush, slide, bronze, spacer, collar, ISO 2795
// @retired
// @order 2410
// @param bore_diameter float length 8 min=0.5 max=300 label="Bore"
// @param diameter float length 12 min=1 max=400 label="Diameter"
// @param shaft_length float length 12 min=1 max=300 label="Length"
// @param flange_diameter float length 18 min=1 max=500 label="Flange diameter"
// @param flange_height float length 2 min=0.2 max=100 label="Flange thickness"
float sdf(vec3 p)
{
   // the flange stands on z = 0, the sleeve points up; the length includes the flange
   float bore = 0.5 * bore_diameter;
   float sleeve = max(0.5 * diameter, 1.1 * bore);
   float flange = max(0.5 * flange_diameter, sleeve + 0.1 * flange_height);
   float low = min(flange_height, 0.8 * shaft_length);
   float edge = min(0.2 * (sleeve - bore), 0.2 * low);
   vec2 q = vec2(length(p.xy), p.z);
   vec4 s = machineFrom(q, vec2(bore + edge, 0.0));
   s = machineTo(s, q, vec2(flange - 0.5 * edge, 0.0));
   s = machineTo(s, q, vec2(flange, 0.5 * edge));
   s = machineTo(s, q, vec2(flange, low - 0.5 * edge));
   s = machineTo(s, q, vec2(flange - 0.5 * edge, low));
   s = machineTo(s, q, vec2(sleeve, low));
   s = machineTo(s, q, vec2(sleeve, max(shaft_length - 2.0 * edge, low)));
   s = machineTo(s, q, vec2(sleeve - edge, shaft_length));
   s = machineTo(s, q, vec2(bore + edge, shaft_length));
   s = machineTo(s, q, vec2(bore, shaft_length - edge));
   s = machineTo(s, q, vec2(bore, edge));
   s = machineTo(s, q, vec2(bore + edge, 0.0));
   return machineDistance(s);
}
