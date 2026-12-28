// @node steam_deck_trackpad
// @name Deck Trackpad
// @category Showcase
// @order 1003
// @hidden
// Square trackpad plate (32.3 mm, 3.2 mm corner radius), 0.8 mm proud of the front face.
// Local frame: origin at the centre of the pad on the front face, z out of the screen.
float sdf(vec3 p)
{
   float d2 = sdRoundBox2(p.xy, vec2(16.15, 16.15), 3.2);
   return extrudeRound(d2, p.z, -1.0, 0.8, 0.22);
}
