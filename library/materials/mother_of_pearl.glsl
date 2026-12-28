// @node mother_of_pearl
// @name Mother of Pearl
// @category Materials
// @order 17
// @param color vec3 color 0.90 0.82 0.72 min=0 max=1 label="Colour"
// @param shimmer float scalar 0.3 min=0 max=1 label="Shimmer"
// @param scale float length 28 min=0.1 label="Band width"
// @param roughness float scalar 0.24 min=0.02 max=1
// @param gloss float scalar 0.35 min=0 max=1 label="Gloss"
// @param glow float scalar 0 min=0 max=1 label="Lets light through"
// Nacre: thin layers that shine in soft pinks and greens, which wander over the surface and change with the angle it is
// seen from. A thin piece may let light through and glow when lit from behind (path traced pictures).
Look material(SurfaceInfo info)
{
   float facing = abs(dot(info.normal, surface_ray));
   vec3 q = info.local / scale;
   float layers = 1.6 * fbm(q) + 0.5 * noise(q * 2.7 + 9.0) + 1.5 * facing;
   // rose, gold and aqua follow each other as the layers get thicker
   vec3 share = 0.5 + 0.5 * cos(6.28318530718 * (layers + vec3(0.0, 0.333, 0.667)));
   share /= share.x + share.y + share.z;
   vec3 tint = share.x * vec3(1.30, 0.78, 0.98) + share.y * vec3(1.16, 1.02, 0.66) + share.z * vec3(0.66, 1.10, 1.26);
   return Look(color * mix(vec3(1.0), tint, shimmer), roughness, gloss, vec3(0.0), glow);
}
