// @node corner_guard
// @name Corner Guard
// @category Props
// @tags corner protector, chest corner, crate, trunk, flight case, box, metal, brass, fitting
// @order 3040
// @dress basic color=0.17,0.165,0.16 roughness=0.42 metallic=0.85
// @param size float length 18 min=0.5 max=2000 label="Leg length"
// @param thickness float length 1.2 min=0.05 max=100 label="Thickness"
// @param rounding float length 2 min=0.05 max=200 label="Rounding"
// @param rivets float count 1 choices=Plain|Rivets label="Rivets"
float sdf(vec3 p)
{
   // the corner of the box it covers is the origin; the box lies behind it: towards -x, +y and -z
   vec3 q = vec3(-p.y, p.x, p.z);
   float t = min(thickness, 0.4 * size);
   float radius = min(rounding, t + 0.3 * size);
   vec3 w = q - t + radius;
   float most = max(q.x, max(q.y, q.z));
   float d = min(max(w.x, max(w.y, w.z)), 0.0) + length(max(w, 0.0)) - radius;
   d = max(d, max(-most, -size - min(q.x, min(q.y, q.z))));
   if (rivets > 0.5)
   {
      // one on each leg: turn the leg the point is on to the top
      if (q.x > q.y && q.x > q.z) q = vec3(q.y, q.z, q.x);
      else if (q.y > q.z) q = vec3(q.z, q.x, q.y);
      float head = 0.11 * size;
      d = min(d, machineRivet(vec3(q.x + 0.55 * size, q.y + 0.55 * size, q.z - t), head, min(0.5 * t, head)));
   }
   return d;
}
