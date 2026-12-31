// @node deck_glyph_dots
// @name Deck Quick Access Dots
// @category Masks
// @retired
// @order 124
// Three dots on the Quick Access pill. Local frame of the Quick Access pill object.
float mask(SurfaceInfo info)
{
   vec2 q = info.local.xy;
   float dots = length(q - vec2(-2.1, 0.0)) - 0.5;
   dots = min(dots, length(q) - 0.5);
   dots = min(dots, length(q - vec2(2.1, 0.0)) - 0.5);
   float ink = smoothstep(0.07, -0.07, dots);
   return clamp(ink * smoothstep(0.12, 0.25, info.local.z), 0.0, 1.0);
}
