// @node sand_grains
// @name Sand Grains
// @category Patterns
// @order 36
// @param grain float length 0.4 min=0.05 label="Grain size"
// The rough skin of loose sand: single grains, with small heaps of them.
float pattern(SurfaceInfo info)
{
   vec3 q = info.local / grain;
   return 0.6 * noise(q) + 0.3 * noise(q * 0.37 + 9.0) + 0.3 * noise(q * 0.12 + 21.0);
}
