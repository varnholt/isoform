// @node height
// @name Height
// @category Masks
// @order 40
// @param bottom float length 0 label="From height"
// @param top float length 20 label="To height"
float mask(SurfaceInfo info)
{
   // 0 at or below the first height, 1 at or above the second, world Z
   return smoothstep(bottom, top, info.position.z);
}
