// @node steam_deck_display
// @name Deck Display
// @category Showcase
// @order 1002
// Active panel of the Steam Deck (151.7 x 95.2 mm). Sits 0.05 mm above the cover glass so it draws in front of it.
// Local frame: origin at the centre of the screen, x right, y towards the top edge, z out of the screen.
float dd_sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float dd_extrude(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float sdf(vec3 p)
{
   float d2 = dd_sdRoundBox2(p.xy, vec2(75.85, 47.6), 1.2);
   return dd_extrude(d2, p.z, -0.2, 0.05, 0.02);
}
