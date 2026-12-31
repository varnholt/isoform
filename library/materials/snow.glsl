// @node snow
// @name Snow
// @category Materials
// @order 73
// @param color vec3 color 0.9 0.93 0.97 min=0 max=1 label="Colour"
Look material(SurfaceInfo info)
{
   return Look(color * (0.95 + 0.05 * fbm(info.local * 0.6)), 0.8, 0.0, vec3(0.0), 0.0);
}
