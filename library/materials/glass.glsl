// @node glass
// @name Glass
// @category Materials
// @order 90
// @param color vec3 color 0.95 0.98 1 min=0 max=1 label="Tint"
// @param clarity float scalar 0.95 min=0 max=1
// @param roughness float scalar 0.05 min=0 max=1
// See-through: shows a reflection and lets the rest of the light through, tinted by the colour.
// Model clear parts as thin shells, so what is inside stays a separate surface.
Look material(SurfaceInfo info)
{
   return Look(color, roughness, 0.0, vec3(0.0), clarity);
}
