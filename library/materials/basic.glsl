// @node basic
// @name Basic
// @category Materials
// @order 10
// @param color vec3 color 0.75 0.75 0.78 min=0 max=1 label="Colour"
// @param roughness float scalar 0.45 min=0 max=1
// @param metallic float scalar 0 min=0 max=1
Look material(SurfaceInfo info)
{
   return Look(color, roughness, metallic, vec3(0.0), 0.0);
}
