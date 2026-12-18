// @node spots
// @name Noise Spots
// @category Masks
// @order 50
// @param scale float length 10 min=0.1 label="Spot size"
// @param coverage float scalar 0.4 min=0 max=1
// @param softness float scalar 0.1 min=0 max=1
float mask(SurfaceInfo info)
{
   float n = fbm(info.local / scale);
   float threshold = 1.0 - coverage;
   return smoothstep(threshold - 0.5 * softness, threshold + 0.5 * softness + 0.001, n);
}
