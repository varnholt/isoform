// @node steam_deck_usb
// @name Deck USB-C Connector
// @category Showcase
// @order 1010
// @hidden
// USB-C tongue inside the top edge slot (6 x 0.7 mm, 1.3 mm tall).
// Local frame: origin at the tongue centre on the slot floor, x along the edge, y up, z out of the screen.
float sdf(vec3 p)
{
   float d2 = sdRoundBox2(p.xz, vec2(3.0, 0.35), 0.3);
   return extrudeRound(d2, p.y, -0.4, 1.3, 0.08);
}
