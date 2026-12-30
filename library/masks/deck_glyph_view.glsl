// @node deck_glyph_view
// @name Deck View Icon
// @category Masks
// @retired
// @order 121
// View button icon: two overlapping screens. Local frame of the View pill object.
float mask(SurfaceInfo info)
{
   vec2 q = info.local.xy;
   float v1 = abs(sdRoundBox2(q - vec2(-0.55, 0.25), vec2(0.95, 0.68), 0.28)) - 0.15;
   float v2 = abs(sdRoundBox2(q - vec2(0.55, -0.25), vec2(0.95, 0.68), 0.28)) - 0.15;
   float ink = smoothstep(0.06, -0.06, min(v1, v2));
   return clamp(ink * smoothstep(0.7, 0.9, info.local.z), 0.0, 1.0);
}
