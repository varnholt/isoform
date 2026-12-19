// @node porcelain
// @name Porcelain
// @category Materials
// @order 56
// @param color vec3 color 0.9 0.87 0.8 min=0 max=1 label="Glaze colour"
// @param tint vec3 color 0.6 0.72 0.88 min=0 max=1 label="Pooling tint"
// @param pooling float scalar 0.35 min=0 max=1 label="Glaze pooling"
// @param roughness float scalar 0.07 min=0 max=1
Look material(SurfaceInfo info)
{
   // glossy ivory glaze with soft blue-grey pooling where the pattern gathers
   vec3 q = info.local / 9.0;
   float cloud = fbm(q);
   float pool = smoothstep(0.45, 0.75, cloud) * pooling;
   vec3 c = mix(color, tint, pool) * (0.95 + 0.08 * noise(q * 4.0));
   return Look(c, clamp(roughness + 0.08 * pool, 0.01, 1.0), 0.0, vec3(0.0), 0.0);
}
