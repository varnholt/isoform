// @node pipe_tee
// @name Pipe Tee
// @category Pipes
// @tags cross, branch, fitting, plumbing, junction, T-piece, duct
// @order 2820
// @param pipe float length 22 min=1 max=1000 label="Pipe diameter"
// @param wall float length 2 min=0.1 max=100 label="Wall"
// @param run float length 70 min=2 max=3000 label="Length"
// @param branch float length 35 min=1 max=3000 label="Branch length"
// @param collar float length 10 min=0 max=500 label="Collar length"
// @param kind float count 0 choices=Tee|Cross label="Shape"
float sdf(vec3 p)
{
   // the run lies along x and the branch points up; both axes meet at the origin
   float ro = 0.5 * pipe;
   float t = min(wall, 0.6 * ro);
   float ri = ro - t;
   float rc = collar > 0.0 ? ro + 0.8 * t : ro;
   float edge = min(0.3 * t, 0.2 * collar);
   float least = 1.1 * rc + collar;
   vec3 q = vec3(abs(p.x), p.y, kind > 0.5 ? abs(p.z) : p.z);
   float r1 = length(vec2(q.y, q.z));
   float r2 = length(vec2(q.x, q.y));
   float end1 = max(0.5 * run, least) - q.x;
   float end2 = max(branch, least) - q.z;
   float d = min(metricIntersect(r1 - ro, -end1), metricIntersect(r2 - ro, max(-end2, -q.z)));
   d = max(d, -min(r1 - ri, max(r2 - ri, -q.z)));
   if (collar > 0.0)
   {
      d = min(d, machinePipeEnd(vec2(r1, end1), ri, rc, collar, edge));
      d = min(d, machinePipeEnd(vec2(r2, end2), ri, rc, collar, edge));
   }
   return d;
}
