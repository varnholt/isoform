// @node deck_back_seam
// @name Rear Shell Seam
// @category Masks
// @order 150
float mask_deck_back_seam_outline(vec2 p)
{
   float cy = 0.5 * (58.37 - 58.45);
   float hy = 0.5 * (58.37 + 58.45);
   float r = (p.y > cy) ? 21.4 : 30.8;
   vec2 q = abs(p) - vec2(149.15 - r, hy - r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float mask(SurfaceInfo info)
{
   float seam = abs(mask_deck_back_seam_outline(info.local.xy) + 10.0) - 0.55;
   float back = 1.0 - smoothstep(-19.8, -18.2, info.local.z);
   return smoothstep(0.25, -0.25, seam) * back;
}
