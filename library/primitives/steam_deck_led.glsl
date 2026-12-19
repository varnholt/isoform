// @node steam_deck_led
// @name Deck Status LED
// @category Showcase
// @order 1011
// Power LED window on the top edge (1.75 x 1.5 mm).
// Local frame: origin at the LED centre on the window floor, x along the edge, y up, z out of the screen.
float ld_sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float ld_extrude(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float sdf(vec3 p)
{
   float d2 = ld_sdRoundBox2(p.xz, vec2(0.875, 0.75), 0.55);
   return ld_extrude(d2, p.y, -0.2, 0.12, 0.02);
}
