// @node steam_deck_pill_small
// @name Deck View Menu Pill
// @category Showcase
// @order 1007
// @hidden
// Small pill button (8.6 x 3.4 mm, 1.7 mm end radius, 1.24 mm proud) for View and Menu.
// Local frame: origin at the pill centre on the front face, z out of the screen.
float sdf(vec3 p)
{
   float d2 = sdRoundBox2(p.xy, vec2(4.3, 1.7), 1.7);
   return extrudeRound(d2, p.z, -3.5, 1.24, 0.35);
}
