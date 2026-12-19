// @node deck_glyph_view
// @name Deck View Icon
// @category Masks
// @order 121
// View button icon: two overlapping screens. Local frame of the View pill object.
float gv_rb(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float mask(SurfaceInfo info)
{
   vec2 q = info.local.xy;
   float v1 = abs(gv_rb(q - vec2(-0.55, 0.25), vec2(0.95, 0.68), 0.28)) - 0.15;
   float v2 = abs(gv_rb(q - vec2(0.55, -0.25), vec2(0.95, 0.68), 0.28)) - 0.15;
   float ink = smoothstep(0.06, -0.06, min(v1, v2));
   return clamp(ink * smoothstep(0.7, 0.9, info.local.z), 0.0, 1.0);
}
