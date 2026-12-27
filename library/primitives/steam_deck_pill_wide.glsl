// @node steam_deck_pill_wide
// @name Deck Steam Quick Pill
// @category Showcase
// @order 1008
// @hidden
// Wide pill button (16.05 x 6.4 mm, 3.2 mm end radius, 0.40 mm proud) for STEAM and Quick Access.
// Local frame: origin at the pill centre on the front face, z out of the screen.
float sdf(vec3 p)
{
   float d2 = sdRoundBox2(p.xy, vec2(8.02, 3.2), 3.2);
   return extrudeRound(d2, p.z, -1.5, 0.40, 0.15);
}
