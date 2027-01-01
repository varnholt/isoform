// @node rope
// @name Rope
// @category Structure
// @tags cord, string, hanging, twisted, strands, ship, bridge, well, handle, cable
// @order 2794
// @dress basic color=0.42,0.29,0.15 roughness=0.95 metallic=0
// @param span float length 100 min=1 max=10000 label="Length"
// @param diameter float length 8 min=0.2 max=500 label="Diameter"
// @param strands float count 3 min=3 max=6 label="Strands"
// @param lay float length 26 min=0.5 max=5000 label="Length per twist"
// @param fibres float scalar 1 min=0 max=2 label="Fibres"
// @param curve float angle 0 min=0 max=330 label="Hang"
float sdf(vec3 p)
{
   // along x through the origin, which is the lowest point when it hangs
   float count = floor(strands + 0.5);
   // the strands are pressed together: circles that reach into each other
   float share = 2.05 * sin(3.14159265 / count);
   float ring = 0.5 * diameter / (1.0 + share);
   float strand = ring * share;
   float bow = min(curve, span / (1.2 * diameter));
   bool hangs = bow > 1e-3;
   float turn = 6.28318530718 / max(lay, 2.5 * diameter);
   float along = p.x;
   float up = p.z;
   float tight = 1.0;
   if (hangs)
   {
      float reach = span / bow;
      up = reach - length(vec2(p.x, reach - p.z));
      along = reach * atan(p.x, reach - p.z);
      tight = reach / (reach - 0.6 * diameter);
   }
   float r = length(vec2(p.y, up));
   float twist = turn * along;
   float a = atan(up, p.y) - twist;
   float off = machineSector(a, count);
   vec2 q = r * vec2(cos(off), sin(off)) - vec2(ring, 0.0);
   // the fibres run along the rope, against the twist of the strands, and sink in where two strands touch, so that
   // those of both meet there
   float beside = off * count / 3.14159265;
   float relief = 0.035 * fibres * strand * (1.0 - beside * beside * beside * beside);
   float fibre = relief * cos(14.0 * (atan(q.y, q.x) + a - off + twist));
   float d = length(q) - strand - fibre;
   float steep = 0.5 * diameter * turn * tight;
   float fibre_slope = fibres * (0.49 + 0.14 * share * count / 3.14159265);
   d /= sqrt(1.0 + steep * steep) * sqrt(1.0 + fibre_slope * fibre_slope);
   return metricIntersect(d, abs(along) - 0.5 * span);
}
