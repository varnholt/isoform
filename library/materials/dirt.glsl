// @node dirt
// @name Dirt
// @category Materials
// @order 70
// @param color vec3 color 0.12 0.09 0.06 min=0 max=1 label="Colour"
Look material(SurfaceInfo info)
{
   return Look(color * (0.8 + 0.4 * noise(info.local * 1.5)), 1.0, 0.0, vec3(0.0), 0.0);
}
