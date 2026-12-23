// @node lcd
// @name Backlit LCD
// @category Materials
// @order 96
// @param brightness float scalar 1.2 min=0 max=4 label="Brightness"
Look material(SurfaceInfo info)
{
   // A lit display: the picture comes from an image layer on top, which also tints the emission.
   // Without an image the panel is a dim dark gloss.
   return Look(vec3(0.015), 0.85, 0.0, vec3(brightness), 0.0);
}
