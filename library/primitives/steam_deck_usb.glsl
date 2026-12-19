// @node steam_deck_usb
// @name Deck USB-C Connector
// @category Showcase
// @order 1010
// USB-C tongue inside the top edge slot (6 x 0.7 mm, 1.3 mm tall).
// Local frame: origin at the tongue centre on the slot floor, x along the edge, y up, z out of the screen.
float us_sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float us_extrude(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float sdf(vec3 p)
{
   float d2 = us_sdRoundBox2(p.xz, vec2(3.0, 0.35), 0.3);
   return us_extrude(d2, p.y, -0.4, 1.3, 0.08);
}
