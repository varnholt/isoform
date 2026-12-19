// @node steam_deck_trackpad
// @name Deck Trackpad
// @category Showcase
// @order 1003
// Square trackpad plate (32.3 mm, 3.2 mm corner radius), 0.8 mm proud of the front face.
// Local frame: origin at the centre of the pad on the front face, z out of the screen.
float tp_sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float tp_extrude(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float sdf(vec3 p)
{
   float d2 = tp_sdRoundBox2(p.xy, vec2(16.15, 16.15), 3.2);
   return tp_extrude(d2, p.z, -1.0, 0.8, 0.22);
}
