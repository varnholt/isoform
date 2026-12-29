// @node sand
// @name Sand
// @category Materials
// @order 72
// @param color vec3 color 0.68 0.52 0.33 min=0 max=1 label="Colour"
// @param grain float length 0.5 min=0.05 label="Grain size"
Look material(SurfaceInfo info)
{
   // grains of slightly different colour, a few of them dark
   float shade = noise(info.local / grain);
   float dark = smoothstep(0.8, 0.9, noise(info.local / grain * 1.3 + 40.0));
   return Look(color * (0.75 + 0.5 * shade) * (1.0 - 0.5 * dark), 0.95, 0.0, vec3(0.0), 0.0);
}
