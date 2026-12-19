// @node steam_deck_pill_wide
// @name Deck Steam Quick Pill
// @category Showcase
// @order 1008
// Wide pill button (16.05 x 6.4 mm, 3.2 mm end radius, 0.40 mm proud) for STEAM and Quick Access.
// Local frame: origin at the pill centre on the front face, z out of the screen.
float pw_sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float pw_extrude(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float sdf(vec3 p)
{
   float d2 = pw_sdRoundBox2(p.xy, vec2(8.02, 3.2), 3.2);
   return pw_extrude(d2, p.z, -1.5, 0.40, 0.15);
}
