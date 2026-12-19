// @node carbon
// @name Carbon Fibre
// @category Materials
// @order 45
// @param color vec3 color 0.14 0.15 0.17 min=0 max=1 label="Fibre colour"
// @param resin vec3 color 0.016 0.019 0.025 min=0 max=1 label="Resin colour"
// @param tow float length 2.4 min=0.4 label="Weave size"
// @param weave float scalar 0.95 min=0 max=1 label="Weave contrast"
Look material(SurfaceInfo info)
{
   // 2x2 twill: each square shows warp or weft strands, rounded over the tows below
   vec2 u = info.local.xy / tow;
   vec2 cell = floor(u);
   vec2 f = fract(u) - 0.5;
   bool warp = mod(cell.x + cell.y, 4.0) < 2.0;
   float across = warp ? f.x : f.y;
   float along = warp ? f.y : f.x;
   float strand = 0.5 + 0.5 * cos(across * 25.13);
   float crown = sqrt(max(0.0, 1.0 - 4.0 * across * across));
   float tone = (warp ? 1.0 : 0.68) * (0.55 + 0.45 * crown) * (0.62 + 0.38 * strand);
   tone *= 0.86 + 0.14 * cos((along + (warp ? 0.0 : 0.25)) * 6.28318);
   vec3 c = mix(resin, color, clamp(tone, 0.0, 1.0) * weave);
   float r = clamp(0.34 - 0.2 * weave * tone, 0.05, 1.0);
   return Look(c, r, 0.05, vec3(0.0), 0.0);
}
