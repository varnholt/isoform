// @node watch_strap
// @name Watch Strap
// @category Mechanical
// @retired
// @order 1068
// @param width float length 200 min=1 label="Width at the watch"
// @param narrow float length 160 min=1 label="Width at the back"
// @param reach float length 275 min=1 label="Half length"
// @param drop float length 235 min=1 label="Half drop"
// @param thickness float length 20 min=0.1 label="Thickness"
// @param stitch float length 15 min=0.5 label="Stitch length"
// A closed strap: an upright loop around the X axis, open at the top where the case sits, padded near the case, with a
// seam along both rims. The top of the loop is at z = 0. The Part mask gives each part its own material: 1 strap, 2 seam.
float sdf(vec3 p)
{
   vec2 q = vec2(p.y, p.z + drop);
   vec2 axes = vec2(reach, drop);
   float k = length(q / axes);
   float middle = k * (k - 1.0) / max(length(q / (axes * axes)), 1e-4);
   float up = clamp(q.y / drop, -1.0, 1.0);  // 1 at the case, -1 at the bottom
   float x = abs(p.x);
   float half_width = 0.5 * mix(narrow, width, smoothstep(-0.8, 0.7, up));
   float rim = clamp((half_width - x) / (0.34 * half_width), 0.0, 1.0);
   // padding: thick along the middle, thinner outside the seam
   float pad = thickness * mix(0.62, 0.8 + 0.45 * smoothstep(-0.2, 0.8, up), smoothstep(0.15, 1.0, rim));
   vec2 w = vec2(x - half_width, abs(middle - 0.5 * (pad - thickness * 0.62)) - 0.5 * pad) + 0.16 * thickness;
   float d = min(max(w.x, w.y), 0.0) + length(max(w, 0.0)) - 0.16 * thickness;
   // the round case takes the top of the loop
   float opening = min(0.7 * (0.68 * reach - length(p.xy)), q.y);
   d = max(d, opening);
   // and the leather lies flat against its side
   float flat_top = q.y - 0.77 * drop;
   float soft = 0.4 * thickness;
   float h = max(soft - abs(d - flat_top), 0.0) / soft;
   d = max(d, flat_top) + 0.25 * h * h * soft;
   surface_part = 1.0;

   // seam: short threads lying in the leather, following the loop
   float along = atan(q.x / axes.x, q.y / axes.y) * 0.5 * (reach + drop);
   float row = along / (1.45 * stitch);
   float s = (row - floor(row) - 0.5) * 1.45 * stitch;
   float surface = 0.5 * (pad - thickness * 0.62) + 0.5 * pad;
   vec3 t = vec3(x - half_width + 0.36 * thickness, max(abs(s) - 0.42 * stitch, 0.0), middle - surface + 0.02 * thickness);
   float sag = 0.05 * thickness * (s * s) / (0.18 * stitch * stitch);
   float thread = length(vec3(t.xy, t.z + sag)) - 0.085 * thickness;
   thread = max(thread, min(0.7 * (0.86 * reach - abs(p.y)), q.y));
   if (thread < d)
   {
      d = thread;
      surface_part = 2.0;
   }
   return 0.65 * d;
}
