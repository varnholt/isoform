// @node steam_deck_dpad
// @name Deck D-pad
// @category Showcase
// @order 1005
// Cross D-pad button (22 mm across, 8.7 mm arms), top rising from 1.74 mm at the centre to 2.50 mm at the arm ends.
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

float sdf(vec3 p)
{
   vec2 q = p.xy;
   float d = length(q);
   float top = 1.74 + 0.062 * d + 0.0013 * dot(q, q);
   float cross2 = dp_sdCross2(q, 11.05, 4.35, 0.9);
   return max(cross2, max((p.z - top) * 0.6, -4.6 - p.z));
}
