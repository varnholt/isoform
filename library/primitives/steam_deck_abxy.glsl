// @node steam_deck_abxy
// @name Deck A/B/X/Y
// @category Showcase
// @order 1006
// Four domed face buttons (8.7 mm wide, 2.50 mm high dome, 17.5 mm spacing in a diamond).
// Valve's top is a sphere of 11 mm radius, joined to the 4.37 mm rim by a 0.9 mm round.
// Local frame: origin at the diamond centre on the front face, z out of the screen.
float ab_smin(float a, float b, float k)
{
   float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
   return mix(b, a, h) - k * h * (1.0 - h);
}

float ab_smax(float a, float b, float k)
{
   return -ab_smin(-a, -b, k);
}

float ab_button(vec3 p, vec2 offset, float height)
{
   vec2 q = vec2(length(p.xy - offset), p.z);
   float dome = length(q - vec2(0.0, height - 11.0)) - 11.0;
   float wall = q.x - 4.37;
   return max(ab_smax(dome, wall, 0.9), -3.6 - p.z);
}

float sdf(vec3 p)
{
   // Valve's CAD sits B 0.56 mm lower than the other three buttons, and that is how the reference looks
   float d = ab_button(p, vec2(0.0, -8.75), 2.5);       // A
   d = min(d, ab_button(p, vec2(8.75, 0.0), 1.94));     // B
   d = min(d, ab_button(p, vec2(-8.75, 0.0), 2.5));     // X
   d = min(d, ab_button(p, vec2(0.0, 8.75), 2.5));      // Y
   return d;
}
