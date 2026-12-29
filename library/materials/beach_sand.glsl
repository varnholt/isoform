// @node beach_sand
// @name Beach Sand
// @category Materials
// @order 52
// @param color vec3 color 0.70 0.62 0.50 min=0 max=1 label="Sand"
// @param dark vec3 color 0.36 0.20 0.11 min=0 max=1 label="Dark grains"
// @param share float scalar 0.10 min=0 max=1 label="Share of dark grains"
// @param grain float length 0.7 min=0.05 label="Grain size"
// @param wet_below float length -1000 label="Wet below"
// @bump sand_grains strength=0.5 shade=0
// Loose sand: every grain has its own shade, some are dark, some are clear quartz that glints. Under the height "Wet below"
// (of the pattern's space, usually World) it is wet: darker and shiny.
Look material(SurfaceInfo info)
{
   vec3 cell = floor(info.local / grain + 0.6 * noise(info.local / grain * 0.7));
   float own = surfaceHash(cell);
   float kind = surfaceHash(cell + 17.0);
   vec3 c = color * mix(0.78, 1.14, own) * mix(0.90, 1.08, fbm(info.local / 60.0));
   c = mix(c, dark * mix(0.6, 1.5, own), step(1.0 - share, kind));
   float glint = step(kind, 0.02);
   c = mix(c, vec3(0.88, 0.86, 0.82), glint);
   float wet = 1.0 - smoothstep(wet_below - 5.0, wet_below + 5.0, info.local.z + 9.0 * (noise(info.local / 60.0) - 0.5));
   c *= mix(vec3(1.0), vec3(0.42, 0.38, 0.34), wet);
   return Look(c, mix(mix(0.92, 0.18, glint), 0.16, wet), 0.0, vec3(0.0), 0.0);
}
