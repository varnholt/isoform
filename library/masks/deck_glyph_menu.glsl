// @node deck_glyph_menu
// @name Deck Menu Icon
// @category Masks
// @retired
// @order 122
// Menu button icon: three horizontal bars. Local frame of the Menu pill object.
float mask(SurfaceInfo info)
{
   vec2 q = info.local.xy;
   float bars = sdRoundBox2(q - vec2(0.0, 0.62), vec2(1.15, 0.16), 0.16);
   bars = min(bars, sdRoundBox2(q - vec2(0.0, 0.0), vec2(1.15, 0.16), 0.16));
   bars = min(bars, sdRoundBox2(q - vec2(0.0, -0.62), vec2(1.15, 0.16), 0.16));
   float ink = smoothstep(0.06, -0.06, bars);
   return clamp(ink * smoothstep(0.7, 0.9, info.local.z), 0.0, 1.0);
}
