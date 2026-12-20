// @node steam_deck_dpad
// @name Deck D-pad
// @category Showcase
// @order 1005
// Cross D-pad button (22.1 mm across, 8.7 mm arms, top 1.75 mm at the centre rising to 2.50 mm).
// The top runs over into the sides with a 0.9 mm round, as Valve's d-pad does.
// Local frame: origin at the D-pad centre on the front face, z out of the screen.
float dp_sdRoundBox2(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float dp_sdCross2(vec2 p, float L, float W, float r)
{
   return min(dp_sdRoundBox2(p, vec2(L, W), r), dp_sdRoundBox2(p, vec2(W, L), r));
}

float dp_smin(float a, float b, float k)
{
   float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
   return mix(b, a, h) - k * h * (1.0 - h);
}

float dp_smax(float a, float b, float k)
{
   return -dp_smin(-a, -b, k);
}

float dp_top(vec2 q)
{
   // Fitted through Valve's measured heights: 1.745 at the centre, 2.18 at 5 mm, 2.497 at 10.2 mm.
   float d = length(q);
   return 2.497 - 0.752 * pow(max(1.0 - d / 10.2, 0.0), 1.35);
}

float sdf(vec3 p)
{
   float cross2 = dp_sdCross2(p.xy, 11.05, 4.35, 0.9);
   float body = dp_smax(cross2, p.z - dp_top(p.xy), 0.9);
   return max(body, -4.6 - p.z);
}
