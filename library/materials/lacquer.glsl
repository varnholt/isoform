// @node lacquer
// @name Gloss Lacquer
// @category Materials
// @order 15
// @param color vec3 color 0.86 0.87 0.9 min=0 max=1 label="Colour"
// @param roughness float scalar 0.05 min=0.01 max=1
// @param reflection float scalar 0.35 min=0 max=1 label="Coat reflection"
Look material(SurfaceInfo info)
{
   // high-gloss lacquer: the studio environment reflects sharply in the coat, over a deep base colour
   return Look(color, roughness, reflection, vec3(0.0), 0.0);
}
