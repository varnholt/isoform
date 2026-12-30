// @node dust
// @name Dust
// @category Materials
// @order 71
// @param color vec3 color 0.32 0.29 0.25 min=0 max=1 label="Colour"
Look material(SurfaceInfo info)
{
   return Look(color * (0.9 + 0.2 * noise(info.local * 0.7)), 1.0, 0.0, vec3(0.0), 0.0);
}
