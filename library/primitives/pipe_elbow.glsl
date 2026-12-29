// @node pipe_elbow
// @name Pipe Elbow
// @category Pipes
// @tags bend, curve, fitting, plumbing, tube, duct, 90 degree
// @order 2810
// @param pipe float length 22 min=1 max=1000 label="Pipe diameter"
// @param wall float length 2 min=0.1 max=100 label="Wall"
// @param radius float length 30 min=1 max=3000 label="Bend radius"
// @param angle float angle 90 min=10 max=180 label="Angle"
// @param collar float length 10 min=0 max=500 label="Collar length"
float sdf(vec3 p)
{
   // starts on z = 0 and turns from up to the x direction; without a collar the ends are plain
   float ro = 0.5 * pipe;
   float t = min(wall, 0.6 * ro);
   float ri = ro - t;
   float rc = collar > 0.0 ? ro + 0.8 * t : ro;
   float edge = min(0.3 * t, 0.2 * collar);
   float bend = max(radius, 1.1 * rc);
   // both halves look the same: the second one is folded onto the first
   vec2 v = vec2(bend - p.x, p.z - collar);
   vec2 n = vec2(-sin(0.5 * angle), cos(0.5 * angle));
   v -= 2.0 * max(dot(v, n), 0.0) * n;
   float r = length(vec2(bend - v.x, p.y));
   float round_r = v.y > 0.0 ? length(vec2(bend - length(v), p.y)) : r;
   float d = metricIntersect(max(round_r - ro, ri - round_r), -collar - v.y);
   if (collar > 0.0) d = min(d, machinePipeEnd(vec2(r, v.y + collar), ri, rc, collar, edge));
   return d;
}
