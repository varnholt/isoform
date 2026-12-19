// @node steam_deck_glass
// @name Deck Cover Glass
// @category Showcase
// @order 1001
// Front cover glass of the Steam Deck (173.6 x 106.5 mm, 4 mm corner radius, 1 mm thick).
// Local frame: origin at the centre of the front face, z = 0 is the top of the glass.
float gl_sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float gl_extrude(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float sdf(vec3 p)
{
   float d2 = gl_sdRoundBox2(p.xy, vec2(86.9, 53.35), 3.95);
   return gl_extrude(d2, p.z, -1.0, 0.0, 0.15);
}
