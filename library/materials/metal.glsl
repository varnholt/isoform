// @node metal
// @name Brushed Metal
// @category Materials
// @order 20
// @param color vec3 color 0.8 0.8 0.82 min=0 max=1 label="Colour"
// @param roughness float scalar 0.3 min=0 max=1
// @param brushing float scalar 0.5 min=0 max=1 label="Brushed streaks"
Look material(SurfaceInfo info)
{
   // streaks along the shape's X axis: noise stretched long in X, fine across it
   float streak = noise(info.local * vec3(0.05, 3.0, 3.0));
   float r = clamp(roughness + brushing * 0.25 * (streak - 0.5), 0.0, 1.0);
   return Look(color * (1.0 - 0.15 * brushing * streak), r, 1.0, vec3(0.0), 0.0);
}
