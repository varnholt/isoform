// @node steam_deck_glass
// @name Deck Cover Glass
// @category Showcase
// @order 1001
// @hidden
// Front cover glass of the Steam Deck (173.6 x 106.5 mm, 4 mm corner radius, 1 mm thick).
// Local frame: origin at the centre of the front face, z = 0 is the top of the glass.
float sdf(vec3 p)
{
   float d2 = sdRoundBox2(p.xy, vec2(86.9, 53.35), 3.95);
   return extrudeRound(d2, p.z, -1.0, 0.0, 0.15);
}
