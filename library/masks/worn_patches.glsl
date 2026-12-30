// @node worn_patches
// @name Worn Patches
// @category Masks
// @order 61
// @param amount float scalar 0.3 min=0 max=1
// @param size float length 15 min=0.05 label="Patch size"
// @param unevenness float scalar 0.6 min=0 max=1
// @param seed float scalar 1 min=0 max=100 step=1
// @param softness float scalar 0.2 min=0 max=1
float mask(SurfaceInfo info)
{
   // the top coat rubbed or flaked off in patches with ragged borders and small chips around them
   float patches = wearNoise(wearPoint(info.local, size, seed));
   float border = wearNoise(wearPoint(info.local, 0.2 * size, seed + 1.0)) - 0.5;
   float wear = patches + 0.45 * unevenness * border;
   float needed = mix(1.03 + 0.225 * unevenness, -0.03 - 0.225 * unevenness, amount);
   float soft = mix(0.01, 0.25, softness);
   return smoothstep(needed - soft, needed + soft, wear) * wearGrain(info.local, 0.15 * size, softness, seed + 2.0);
}
