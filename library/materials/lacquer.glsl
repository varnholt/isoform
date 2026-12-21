// @node lacquer
// @name Gloss Lacquer
// @category Materials
// @order 15
// @param color vec3 color 0.86 0.87 0.9 min=0 max=1 label="Colour"
// @param roughness float scalar 0.05 min=0.01 max=1
// @param reflection float scalar 0.35 min=0 max=1 label="Coat gloss"
Look material(SurfaceInfo info)
{
   // high-gloss lacquer: a clear coat over the paint. It is a dielectric, so it reflects without tinting
   // and never turns metallic; more coat makes the reflection sharper.
   return Look(color, mix(roughness, 0.01, reflection), 0.0, vec3(0.0), 0.0);
}
