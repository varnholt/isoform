// @node cavities
// @name Cavities
// @category Masks
// @order 20
// @param width float length 3 min=0.05 label="Width"
// @param sharpness float scalar 0.3 min=0 max=1
float mask(SurfaceInfo info)
{
   // inner corners, grooves and holes, where dirt collects
   float corner = max(-surfaceCurvature(info.position, info.normal, width), 0.0);
   float enclosed = surfaceOcclusion(info.position, info.normal, width);
   float soft = mix(0.6, 0.02, sharpness);
   return smoothstep(0.1, 0.1 + soft, max(corner, enclosed));
}
