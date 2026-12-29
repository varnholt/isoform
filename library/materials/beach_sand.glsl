// @node beach_sand
// @name Beach Sand
// @category Materials
// @order 52
// @param color vec3 color 0.61 0.575 0.52 min=0 max=1 label="Sand"
// @param dark vec3 color 0.27 0.21 0.165 min=0 max=1 label="Dark grains"
// @param share float scalar 0.05 min=0 max=1 label="Share of dark grains"
// @param grain float length 0.4 min=0.05 label="Grain size"
// @param wet_below float length -1000 label="Wet below"
// @bump sand_grains strength=0.5 shade=0
// Loose sand: every grain has its own shade, some are dark, some are clear quartz that glints. Under the height "Wet below"
// (of the pattern's space, usually World) it is wet: darker and shiny.
Look material(SurfaceInfo info)
{
   if (surface_part >= 2.0)
   {
      // bits of shell, coral and stone on a Sand Bed
      float bit = fract(surface_part) / 0.98;
      float which = fract(bit * 7.31);
      vec3 b = (bit < 0.42) ? vec3(0.70, 0.66, 0.59) : (bit < 0.60) ? vec3(0.42, 0.29, 0.20) : (bit < 0.76) ? vec3(0.21, 0.085, 0.055) : (bit < 0.90) ? vec3(0.20, 0.19, 0.18) : vec3(0.52, 0.36, 0.31);
      b *= mix(0.65, 1.1, which) * mix(0.8, 1.1, noise(info.local * 1.7));
      return Look(b, mix(0.45, 0.9, which), 0.0, vec3(0.0), 0.0);
   }
   vec3 cell = floor(info.local / grain + 0.6 * noise(info.local / grain * 0.7));
   float own = surfaceHash(cell);
   float kind = surfaceHash(cell + 17.0);
   vec3 c = color * mix(0.86, 1.10, own) * mix(0.78, 1.14, fbm(info.local / 75.0)) * mix(0.90, 1.06, noise(info.local / 9.0));
   c = mix(c, dark * mix(0.6, 1.5, own), step(1.0 - share, kind));
   float glint = step(kind, 0.02);
   c = mix(c, vec3(0.88, 0.86, 0.82), glint);
   float wet = 1.0 - smoothstep(wet_below - 5.0, wet_below + 5.0, info.local.z + 9.0 * (noise(info.local / 60.0) - 0.5));
   c *= mix(vec3(1.0), vec3(0.36, 0.34, 0.32), wet);
   return Look(c, mix(mix(0.92, 0.18, glint), 0.03 + 0.15 * smoothstep(0.50, 0.75, fbm(info.local / 38.0 + 7.0)), wet), 0.0, vec3(0.0), 0.0);
}
