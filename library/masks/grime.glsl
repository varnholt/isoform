// @node grime
// @name Grime in Hollows
// @category Masks
// @order 62
// @param amount float scalar 0.6 min=0 max=1
// @param size float length 5 min=0.05 label="Reach"
// @param unevenness float scalar 0.5 min=0 max=1
// @param seed float scalar 1 min=0 max=100 step=1
float mask(SurfaceInfo info)
{
   // dirt that stays where no cloth gets: inner corners, grooves, holes and round what stands on the surface
   float slope = wearSlope(info.position, info.normal, size);
   float corner = -wearCurvature(info.position, info.normal, size, slope);
   float hollow = max(corner, wearOcclusion(info.position, info.normal, size, slope));
   if (hollow < 0.02)
   {
      return 0.0;
   }
   float blotches = 0.7 * wearNoise(wearPoint(info.local, 1.5 * size, seed)) + 0.3 * wearNoise(wearPoint(info.local, 0.3 * size, seed + 1.0));
   float dirt = hollow * mix(1.0, 0.3 + 1.4 * blotches, unevenness);
   float needed = mix(0.95, 0.0, sqrt(amount));
   return smoothstep(needed, needed + 0.45, dirt) * smoothstep(0.02, 0.1, hollow) * step(0.001, amount);
}
