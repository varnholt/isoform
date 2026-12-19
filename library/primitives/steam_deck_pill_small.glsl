// @node steam_deck_pill_small
// @name Deck View Menu Pill
// @category Showcase
// @order 1007
// Small pill button (8.6 x 3.4 mm, 1.7 mm end radius, 1.24 mm proud) for View and Menu.
// Local frame: origin at the pill centre on the front face, z out of the screen.
float ps_sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float ps_extrude(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float sdf(vec3 p)
{
   float d2 = ps_sdRoundBox2(p.xy, vec2(4.3, 1.7), 1.7);
   return ps_extrude(d2, p.z, -3.5, 1.24, 0.35);
}
