// @node basic
// @name Basic
// @category Materials
// @order 10
// @param color vec3 color 0.75 0.75 0.78 min=0 max=1 label="Colour"
// @param roughness float scalar 0.45 min=0 max=1
// @param metallic float scalar 0 min=0 max=1
// @param sheen float scalar 0 min=0 max=1 label="Sheen"
// @param sheen_color vec3 color 1 1 1 min=0 max=1 label="Sheen colour"
Look material(SurfaceInfo info)
{
   return Look(color, roughness, metallic, vec3(0.0), 0.0, sheen, sheen_color);
}
