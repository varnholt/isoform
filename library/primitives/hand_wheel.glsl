// @node hand_wheel
// @name Hand Wheel
// @category Pipes
// @tags valve wheel, valve, crank, steering, spokes, tap, gate valve
// @retired
// @order 2840
// @param diameter float length 80 min=5 max=1000 label="Diameter"
// @param rim float length 9 min=0.5 max=100 label="Rim thickness"
// @param spokes float count 5 min=3 max=8 label="Spokes"
// @param hub float length 22 min=1 max=500 label="Hub diameter"
// @param bore float length 8 min=0.5 max=300 label="Bore"
float sdf(vec3 p)
{
   // lies flat, the hub stands on z = 0
   float bar = min(0.5 * rim, 0.1 * diameter);
   float circle = 0.5 * diameter - bar;
   float count = floor(spokes + 0.5);
   float spoke = 0.45 * bar;
   float hr = clamp(0.5 * hub, 1.5 * spoke / sin(2.51327412 / count), 0.27 * diameter);
   float br = min(0.5 * bore, 0.6 * hr);
   float h = 1.25 * bar;
   float edge = 0.12 * bar;
   float r = length(p.xy);
   float z = p.z - h;
   float d = length(vec2(r - circle, z)) - bar;
   float level = abs(z) - h;
   d = min(d, max(max(metricIntersect(r - hr, level), br - r), 0.7071068 * (r - hr + level + edge)));
   float a = machineSector(atan(p.y, p.x), count);
   vec2 q = vec2(r * cos(a), r * sin(a));
   float middle = 0.5 * (circle + 0.8 * hr);
   return min(d, metricIntersect(length(vec2(q.y, z)) - spoke, abs(q.x - middle) - circle + middle));
}
