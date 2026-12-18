// @node rubber
// @name Rubber
// @category Materials
// @order 30
// @param color vec3 color 0.06 0.06 0.065 min=0 max=1 label="Colour"
// @param roughness float scalar 0.85 min=0 max=1
Look material(SurfaceInfo info)
{
   float grain = noise(info.local * 2.5);
   return Look(color * (0.9 + 0.2 * grain), roughness, 0.0, vec3(0.0), 0.0);
}
