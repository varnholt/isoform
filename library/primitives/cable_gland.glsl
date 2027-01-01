// @node cable_gland
// @name Cable Gland
// @category Electrics
// @tags strain relief, cord grip, wire, feedthrough, waterproof, seal, PG, enclosure
// @order 2690
// @param size float count 1 choices=M12|M16|M20|M25|M32 label="Thread"
// @param cable float length 7 min=1 max=25 label="Cable diameter"
// @param threaded bool scalar 1 label="Real thread"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
// @param panel float length 2 min=0 max=6 label="Panel thickness"
// @param locknut bool scalar 1 label="Lock nut"
// @param wrench_width float length 0 min=0 max=300 zero=standard label="Wrench width"
// @param thread_length float length 0 min=0 max=100 zero=standard label="Thread length"
float sdf(vec3 p)
{
   // the panel's outside is z = 0: the thread goes through it, the cap nut squeezes a rubber seal onto the cable
   vec4 g = machineGland(size);
   float bore = 0.5 * g.w + 0.3;
   float flats = metricOwn(wrench_width, g.y, max(1.16 * g.x, bore / 0.32), 3.0 * g.x);
   g.z = metricOwn(thread_length, g.z, 7.0, 100.0);  // room for three turns
   float pitch = 1.5;
   float major = 0.5 * g.x - clearance;
   float radius = threaded != 0 ? major - metricMinorOffset(pitch) : major;
   float start = 0.5 * pitch - g.z;
   float base = 0.28 * flats;
   float low = base + 0.05 * flats;
   float r = length(p.xy);

   float turns = floor(g.z / pitch - 1.6);
   float thread = threaded != 0 ? metricThread(p - vec3(0.0, 0.0, start), radius, major, pitch, turns) : r - radius;
   float d = max(metricIntersect(thread, max(p.z - 0.5 * base, -g.z - p.z)), 0.7071068 * (r - radius + start - p.z));
   d = min(d, machineNut(p, 0.0, flats, 0.0, base));
   d = min(d, metricIntersect(r - 0.38 * flats, abs(p.z - 0.5 * (base + low + 0.2 * flats)) - 0.5 * (low + 0.2 * flats - base)));
   d = max(d, bore - r);

   float high = low + 0.34 * flats;
   float top = high + 0.3 * flats;
   float wide = 0.44 * flats;
   float open = bore + 0.02 * flats;
   float bend = min(0.2 * flats, wide - open - 0.02 * flats);
   float dome = machineRectangle(vec2(r, p.z - 0.5 * (low + top) - 0.05 * flats), vec2(wide, 0.5 * (top - low) - 0.05 * flats), bend);
   dome = max(dome, low + 0.3 * flats - p.z);
   float cap = min(machineNut(p, 0.0, flats, low, high), dome);
   cap = max(cap, open - r);
   cap = max(cap, min(0.4 * flats - r, low + 0.3 * flats - p.z));
   d = min(d, cap);

   float seal = bore + 0.01 * flats;
   float inner = min(0.5 * cable, seal - 0.06 * flats);
   float lip = min(0.035 * flats, 0.3 * (seal - inner));
   float side = abs(r - 0.5 * (seal + inner)) - 0.5 * (seal - inner);
   float end = p.z - top - 0.01 * flats - lip;
   d = min(d, max(metricIntersect(side, max(end, low + 0.32 * flats - p.z)), 0.7071068 * (side + end + lip)));
   if (locknut != 0) d = min(d, machineNut(p, 0.5 * g.x, 1.05 * flats, -panel - 0.18 * flats, -panel));
   return d;
}
