// @node pipe_clamp
// @name Pipe Clamp
// @category Structure
// @tags saddle clamp, strap, cable clamp, tube holder, bracket, conduit
// @order 2740
// @param pipe float length 20 min=3 max=400 label="Pipe diameter"
// @param width float length 16 min=3 max=200 label="Width"
// @param thickness float length 2 min=0.3 max=20 label="Thickness"
// @param size float count 4 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Screw"
float sdf(vec3 p)
{
   // the feet stand on z = 0 and the pipe lies on it, along the y axis
   float inner = 0.5 * pipe;
   float t = min(thickness, 0.4 * inner);
   float half_width = 0.5 * width;
   float hole = min(metricHoleRadius(size, 1.0), 0.3 * width);
   float start = inner + 2.0 * t;
   float end = start + 5.0 * hole;
   float side = abs(p.y) - half_width;
   vec3 q = vec3(abs(p.x), p.y, p.z);
   float d = machineLeg(q, start, end, half_width, min(1.5 * hole, 0.8 * half_width), t);
   if (q.x < start && q.z < 2.0 * t)
   {
      d = min(d, metricIntersect(abs(length(vec2(q.x - start, q.z - 2.0 * t)) - 1.5 * t) - 0.5 * t, side));
   }
   // the strap: straight up to the middle of the pipe, then round it
   float along = q.z > inner ? length(vec2(q.x, q.z - inner)) : q.x;
   float strap = metricIntersect(abs(along - inner - 0.5 * t) - 0.5 * t, side);
   if (q.z < 2.0 * t) strap = length(vec3(max(abs(q.x - inner - 0.5 * t) - 0.5 * t, 0.0), max(side, 0.0), 2.0 * t - q.z));
   return max(min(d, strap), hole - length(vec2(q.x - start - 2.5 * hole, q.y)));
}
