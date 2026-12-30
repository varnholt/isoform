// @node settled
// @name Settled on Top
// @category Masks
// @order 63
// @param amount float scalar 0.7 min=0 max=1
// @param size float length 12 min=0.05 label="Patch size"
// @param unevenness float scalar 0.4 min=0 max=1
// @param seed float scalar 1 min=0 max=100 step=1
// @param angle float angle 50 min=1 max=90 label="Steepest slope"
// @param softness float scalar 0.5 min=0 max=1
float mask(SurfaceInfo info)
{
   // dust, sand or snow that fell from above: it stays on what faces up and has nothing over it
   float steepest = cos(radians(angle));
   float hold = (info.normal.z - steepest) / (1.0 - steepest);
   if (hold <= 0.0)
   {
      return 0.0;
   }
   float patches = 0.7 * wearNoise(wearPoint(info.local, size, seed)) + 0.3 * wearNoise(wearPoint(info.local, 0.2 * size, seed + 1.0));
   float depth = min(1.5 * hold, 1.0) + unevenness * 1.4 * (patches - 0.5);
   float soft = mix(0.03, 0.5, softness);
   // the first 0.7 of the amount fill up the flat faces, the rest creeps down the slopes
   float flat_covered = 1.0 - 0.7 * unevenness - soft;
   float needed = mix(1.0 + 0.7 * unevenness, flat_covered, min(amount / 0.7, 1.0));
   needed = mix(needed, -0.7 * unevenness - soft, max(amount - 0.7, 0.0) / 0.3);
   float cover = smoothstep(needed, needed + soft, depth) * smoothstep(0.0, 0.1, hold);
   return (cover > 0.0) ? (cover * wearOpenSky(info.position, info.normal, 0.05 * size)) : 0.0;
}
