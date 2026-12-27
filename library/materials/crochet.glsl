// @node crochet
// @name Crochet
// @category Materials
// @order 70
// @bump crochet_stitches strength=1.7 shade=0.95
// @param color vec3 color 0.55 0.4 0.47 min=0 max=1 label="Yarn colour"
// @param roughness float scalar 0.95 min=0 max=1
// @param variation float scalar 0.2 min=0 max=1 label="Dye variation"

// Matte cotton yarn. Picking it also puts the Crochet pattern in the layer's bump, which draws the stitches; change
// their size and rows there. Dye variation lets the colour drift a little from stitch to stitch, as real yarn does.
Look material(SurfaceInfo info)
{
   // slow drift over the toy, and a quicker one about the size of a stitch, so stitches differ a little
   float drift = (noise(info.local * 0.35) - 0.5) + 0.6 * (noise(info.local * 0.6 + 7.3) - 0.5);
   return Look(color * (1.0 + variation * drift), roughness, 0.0, vec3(0.0), 0.0);
}
