// @node thumbstick
// @name Rubber Thumbstick
// @category Materials
// @order 37
// @param color vec3 color 0.07 0.073 0.078 min=0 max=1 label="Colour"
// @param roughness float scalar 0.78 min=0 max=1
// @param texture float scalar 0.8 min=0 max=1 label="Grip texture"
Look material(SurfaceInfo info)
{
   vec2 radial_position = vec2(abs(info.local.x) - 102.8, info.local.y - 34.5);
   float radius = length(radial_position);
   float rings = cos(radius * 6.5);
   float grain = noise(info.local * vec3(12.0, 12.0, 24.0));
   vec3 surface_color = color * (0.94 + texture * 0.04 * rings + texture * 0.03 * (grain - 0.5));
   float surface_roughness = clamp(roughness + texture * (0.1 * rings + 0.05 * (grain - 0.5)), 0.04, 1.0);
   return Look(surface_color, surface_roughness, 0.0, vec3(0.0), 0.0);
}
