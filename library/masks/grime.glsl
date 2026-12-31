// @node grime
// @name Grime in Hollows
// @category Masks
// @order 62
// @param amount float scalar 0.6 min=0 max=1
// @param size float length 5 min=0.05 label="Reach"
// @param unevenness float scalar 0.7 min=0 max=1
// @param seed float scalar 1 min=0 max=100 step=1
float mask(SurfaceInfo info)
{
   // dirt that stays where no cloth gets: inner corners, grooves, holes and round what stands on the surface
#ifdef SHADERTOY_EXPORT
   ShapeAround shape = shapeAround(info.position, info.normal, size, true);
   float hollow = max(-wearCurvature(shape), shape.true_occlusion);
#else
   float slope = wearSlope(info.position, info.normal, size);
   float corner = -wearCurvature(info.position, info.normal, size, slope);
   float hollow = max(corner, wearOcclusion(info.position, info.normal, size, slope));
#endif
   if (hollow < 0.02)
   {
      return 0.0;
   }
   // it gathers on some stretches and is wiped or washed off others, so it never makes an even band
   float stretch = wearNoise(wearPoint(info.local, 7.0 * size, seed));
   float blotches = 0.6 * wearNoise(wearPoint(info.local, 1.7 * size, seed + 1.0)) + 0.4 * wearNoise(wearPoint(info.local, 0.4 * size, seed + 2.0));
   float dirt = hollow * mix(1.0, (0.25 + 1.1 * stretch) * (0.3 + 1.4 * blotches), unevenness);
   float thickness = mix(1.0, 0.5 + 0.5 * wearNoise(wearPoint(info.local, 0.15 * size, seed + 3.0)), unevenness);
   float needed = mix(0.95, 0.0, sqrt(amount));
   return smoothstep(needed, needed + 0.45, dirt) * thickness * smoothstep(0.02, 0.1, hollow) * step(0.001, amount);
}
