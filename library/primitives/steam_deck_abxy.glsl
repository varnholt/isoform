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

float ab_button(vec3 p, vec2 offset, float height, vec2 dome_shift, float dome_radius)
{
   vec2 centre = p.xy - offset;
   float dome = length(vec2(length(centre - dome_shift), p.z) - vec2(0.0, height - dome_radius)) - dome_radius;
   float wall = length(centre) - 4.37;
   return max(ab_smax(dome, wall, 0.9), -3.6 - p.z);
}

float sdf(vec3 p)
{
   // B sits lower than the other three and its dome is pulled 1.72 mm towards the diamond centre:
   // Valve's reference has the peak at 1.93 mm beside the button centre and 1.75 mm at the centre.
   float d = ab_button(p, vec2(0.0, -8.75), 2.5, vec2(0.0), 11.0);                    // A
   d = min(d, ab_button(p, vec2(8.75, 0.0), 1.934, vec2(-1.72, 0.1), 8.0));           // B
   d = min(d, ab_button(p, vec2(-8.75, 0.0), 2.5, vec2(0.0), 11.0));                  // X
   d = min(d, ab_button(p, vec2(0.0, 8.75), 2.5, vec2(0.0), 11.0));                   // Y
   return d;
}
