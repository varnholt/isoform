// @node nacre_waves
// @name Nacre Waves
// @category Patterns
// @order 33
// @param scale float length 14 min=0.1 label="Wave size"
// The soft, uneven swells of polished mother of pearl: folded waves with finer ones on their backs.
float pattern(SurfaceInfo info)
{
   vec3 q = info.local / scale;
   vec3 fold = vec3(noise(q * 0.8), noise(q * 0.8 + 19.0), noise(q * 0.8 + 37.0)) - 0.5;
   return 0.78 * noise(q + 1.6 * fold) + 0.22 * noise(q * 2.6 + 3.0 * fold + 7.0);
}
