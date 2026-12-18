// @node facing_up
// @name Facing Up
// @category Masks
// @order 30
// @param angle float angle 45 min=0 max=180 label="Up to angle"
// @param softness float angle 15 min=0 max=90
float mask(SurfaceInfo info)
{
   // faces that look up, like snow or dust settling
   float tilt = acos(clamp(info.normal.z, -1.0, 1.0));
   return 1.0 - smoothstep(angle - 0.5 * softness, angle + 0.5 * softness, tilt);
}
