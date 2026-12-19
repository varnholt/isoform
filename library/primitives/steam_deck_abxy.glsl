// @node steam_deck_abxy
// @name Deck A/B/X/Y
// @category Showcase
// @order 1006
// Four domed face buttons (8.7 mm diameter, 2.50 mm high dome, 17.5 mm spacing in a diamond).
// Local frame: origin at the diamond centre on the front face, z out of the screen.
float ab_sdEllipsoid(vec3 p, vec3 r)
{
   float k0 = length(p / r);
   float k1 = length(p / (r * r));
   return k0 * (k0 - 1.0) / max(k1, 1e-6);
}

float ab_button(vec3 p, vec2 offset)
{
   vec2 q = p.xy - offset;
   float r = length(q);
   return max(ab_sdEllipsoid(vec3(q, p.z), vec3(5.0, 5.0, 2.5)), max(r - 4.35, -3.6 - p.z));
}

float sdf(vec3 p)
{
   float d = ab_button(p, vec2(0.0, -8.75));       // A
   d = min(d, ab_button(p, vec2(8.75, 0.0)));      // B
   d = min(d, ab_button(p, vec2(-8.75, 0.0)));     // X
   d = min(d, ab_button(p, vec2(0.0, 8.75)));      // Y
   return d;
}
