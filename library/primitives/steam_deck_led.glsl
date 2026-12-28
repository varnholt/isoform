// @node steam_deck_led
// @name Deck Status LED
// @category Showcase
// @order 1011
// @hidden
// Power LED window on the top edge (1.75 x 1.5 mm).
// Local frame: origin at the LED centre on the window floor, x along the edge, y up, z out of the screen.
float sdf(vec3 p)
{
   float d2 = sdRoundBox2(p.xz, vec2(0.875, 0.75), 0.55);
   return extrudeRound(d2, p.y, -0.2, 0.12, 0.02);
}
