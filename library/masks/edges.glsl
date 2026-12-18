// @node edges
// @name Edges
// @category Masks
// @order 10
// @param width float length 1 min=0.05 label="Width"
// @param sharpness float scalar 0.5 min=0 max=1
// @param breakup float scalar 0.5 min=0 max=1 label="Break-up"
float mask(SurfaceInfo info)
{
   // outer edges and corners, as for paint worn off where things get knocked
   float c = max(surfaceCurvature(info.position, info.normal, width), 0.0);
   float n = mix(1.0, 2.0 * noise(info.local / width * 0.8), breakup);
   float soft = mix(0.6, 0.02, sharpness);
   return smoothstep(0.2, 0.2 + soft, c * n);
}
