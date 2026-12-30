// @node strap
// @name Strap
// @category Props
// @tags iron band, metal strip, rivets, chest, door, crate, reinforcement, fitting, plate
// @order 3030
// @dress basic color=0.17,0.165,0.16 roughness=0.42 metallic=0.85
// @param span float length 80 min=1 max=5000 label="Length"
// @param width float length 10 min=0.5 max=2000 label="Width"
// @param thickness float length 1.2 min=0.05 max=100 label="Thickness"
// @param rounding float length 5 min=0 max=1000 label="Round ends"
// @param rivets float count 5 min=0 max=100 label="Rivets"
// @param rivet float length 3 min=0.1 max=200 label="Rivet diameter"
float sdf(vec3 p)
{
   // lies on z = 0 along x, the rivet heads on top
   vec2 half_size = 0.5 * vec2(span, width);
   float least = min(half_size.x, half_size.y);
   float bevel = 0.25 * min(thickness, least);
   float radius = clamp(rounding, 1.2 * bevel, 0.98 * least);
   float plan = machineRectangle(p.xy, half_size, radius);
   float d = metricIntersect(plan, abs(p.z - 0.5 * thickness) - 0.5 * thickness);
   d = max(d, 0.7071068 * (plan + p.z - thickness + bevel));
   float count = floor(rivets + 0.5);
   if (count > 0.5)
   {
      float head = min(0.5 * rivet, min(0.7 * least, 0.4 * span / count));
      float reach = span - 2.0 * half_size.y;
      float pitch = count > 1.5 ? max(reach / (count - 1.0), 2.2 * head) : 1.0;
      d = min(d, machineRivet(vec3(machineRow(p.x, count, pitch), p.y, p.z - thickness), head, min(0.5 * thickness, head)));
   }
   return d;
}
