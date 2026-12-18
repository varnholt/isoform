// @node rust
// @name Rust
// @category Materials
// @order 60
// @param light vec3 color 0.6 0.27 0.09 min=0 max=1 label="Light colour"
// @param dark vec3 color 0.25 0.1 0.04 min=0 max=1 label="Dark colour"
// @param scale float length 4 min=0.1 label="Pattern size"
Look material(SurfaceInfo info)
{
   float t = fbm(info.local / scale);
   return Look(mix(dark, light, smoothstep(0.3, 0.7, t)), 0.95, 0.0, vec3(0.0), 0.0);
}
