// @node steam_deck_display
// @name Deck Display
// @category Showcase
// @order 1002
// @hidden
// Active panel of the Steam Deck (151.7 x 95.2 mm). Sits 0.05 mm above the cover glass so it draws in front of it.
// Local frame: origin at the centre of the screen, x right, y towards the top edge, z out of the screen.
float sdf(vec3 p)
{
   float d2 = sdRoundBox2(p.xy, vec2(75.85, 47.6), 1.2);
   return extrudeRound(d2, p.z, -0.2, 0.05, 0.02);
}
