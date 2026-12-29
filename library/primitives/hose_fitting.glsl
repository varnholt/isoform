// @node hose_fitting
// @name Hose Fitting
// @category Pipes
// @tags barb, hose tail, nipple, connector, pneumatic, water, tube, hydraulic
// @order 2850
// @param hose float length 10 min=2 max=100 label="Hose diameter"
// @param barbs float count 4 min=1 max=10 label="Barbs"
// @param thread_size float length 13 min=3 max=100 label="Thread diameter"
// @param thread_length float length 10 min=1 max=100 label="Thread length"
// @param threaded bool scalar 1 label="Real thread"
float sdf(vec3 p)
{
   // the hexagon stands on z = 0, the thread points down and the barbs up
   float tube = 0.5 * hose;
   float major = 0.5 * thread_size;
   float pitch = 0.2 * major;
   float radius = threaded != 0 ? major - metricMinorOffset(pitch) : major;
   float start = 0.5 * pitch - thread_length;
   float flats = 2.6 * max(major, tube);
   float base = 0.4 * flats;
   float bore = 0.68 * min(tube, major);
   float r = length(p.xy);
   float turns = floor(thread_length / pitch - 1.6);
   float side = threaded != 0 ? metricThread(p - vec3(0.0, 0.0, start), radius, major, pitch, turns) : r - radius;
   float d = max(metricIntersect(side, max(p.z - 0.5 * base, -thread_length - p.z)), 0.7071068 * (r - radius + start - p.z));
   d = min(d, machineNut(p, 0.0, flats, 0.0, base));
   float root = 0.94 * tube;
   float step_height = 1.1 * tube;
   float count = floor(barbs + 0.5);
   float low = base + 0.5 * step_height;
   float top = low + count * step_height;
   d = min(d, metricIntersect(r - root, abs(p.z - 0.5 * (0.5 * base + top)) - 0.5 * (top - 0.5 * base)));
   vec2 q = vec2(r, machineRow(p.z - 0.5 * (low + top), count, step_height) + 0.5 * step_height);
   vec4 s = machineFrom(q, vec2(0.0, 0.0));
   s = machineTo(s, q, vec2(1.12 * tube, 0.0));
   s = machineTo(s, q, vec2(1.12 * tube, 0.1 * step_height));
   s = machineTo(s, q, vec2(root, 0.9 * step_height));
   s = machineTo(s, q, vec2(0.0, 0.9 * step_height));
   s = machineTo(s, q, vec2(0.0, 0.0));
   return max(min(d, machineDistance(s)), bore - r);
}
