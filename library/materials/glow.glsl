// @node glow
// @name Glow
// @category Materials
// @order 80
// @param color vec3 color 1 0.55 0.2 min=0 max=1 label="Colour"
// @param strength float scalar 2 min=0 max=100
Look material(SurfaceInfo info)
{
   return Look(color * 0.2, 0.5, 0.0, color * strength, 0.0);
}
