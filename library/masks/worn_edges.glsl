// @node worn_edges
// @name Worn Edges
// @category Masks
// @order 60
// @param amount float scalar 0.5 min=0 max=1
// @param size float length 2 min=0.05 label="Reach"
// @param unevenness float scalar 0.6 min=0 max=1
// @param seed float scalar 1 min=0 max=100 step=1
// @param softness float scalar 0.2 min=0 max=1
float mask(SurfaceInfo info)
{
   // paint knocked off outer edges: more on some stretches than on others, with a ragged border
#ifdef SHADERTOY_EXPORT
   float edge = wearCurvature(shapeAround(info.position, info.normal, size, false));
#else
   float edge = wearCurvature(info.position, info.normal, size, wearSlope(info.position, info.normal, size));
#endif
   if (edge < 0.03)
   {
      return 0.0;
   }
   float stretch = wearNoise(wearPoint(info.local, 6.0 * size, seed));
   float chips = wearNoise(wearPoint(info.local, 0.7 * size, seed + 1.0));
   float wear = edge + unevenness * (1.0 * (stretch - 0.5) + 0.7 * (chips - 0.5));
   float needed = mix(1.05 + 0.85 * unevenness, 0.1, amount);
   float soft = mix(0.02, 0.4, softness);
   return smoothstep(needed - soft, needed + soft, wear) * smoothstep(0.03, 0.12, edge) * wearGrain(info.local, size, softness, seed + 2.0);
}
