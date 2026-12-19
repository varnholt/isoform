// @node trackpad
// @name Textured Trackpad
// @category Materials
// @order 36
// @param color vec3 color 0.05 0.053 0.057 min=0 max=1 label="Colour"
// @param roughness float scalar 0.78 min=0 max=1
// @param texture float scalar 0.35 min=0 max=1 label="Surface texture"
Look material(SurfaceInfo info)
{
   float grain = noise(info.local * vec3(9.0, 9.0, 18.0));
   float stipple = fbm(info.local * vec3(3.0, 3.0, 12.0));
   vec3 surface_color = color * (0.97 + texture * 0.08 * (grain - 0.5) + texture * 0.05 * (stipple - 0.5));
   float surface_roughness = clamp(roughness + texture * 0.08 * (stipple - 0.5), 0.04, 1.0);
   return Look(surface_color, surface_roughness, 0.0, vec3(0.0), 0.0);
}
