// @node steam_deck_dpad
// @name Deck D-pad
// @category Showcase
// @order 1005
// @hidden
// Cross D-pad button (22.1 mm across, 8.7 mm arms, top 1.75 mm at the centre rising to 2.50 mm).
// The top runs over into the sides with a 0.9 mm round, as Valve's d-pad does.
// Local frame: origin at the D-pad centre on the front face, z out of the screen.
float dp_top(vec2 q)
{
   // Fitted through Valve's measured heights: 1.745 at the centre, 2.18 at 5 mm, 2.497 at 10.2 mm.
   float d = length(q);
   return 2.497 - 0.752 * pow(max(1.0 - d / 10.2, 0.0), 1.35);
}

float sdf(vec3 p)
{
   float cross2 = sdCross2(p.xy, 11.05, 4.35, 0.9);
   float body = smax(cross2, p.z - dp_top(p.xy), 0.9);
   return max(body, -4.6 - p.z);
}
