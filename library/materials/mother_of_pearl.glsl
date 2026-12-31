// @node mother_of_pearl
// @name Mother of Pearl
// @category Materials
// @order 17
// @param color vec3 color 0.90 0.84 0.78 min=0 max=1 label="Colour"
// @param shimmer float scalar 0.6 min=0 max=1 label="Shimmer"
// @param scale float length 28 min=0.1 label="Band width"
// @param roughness float scalar 0.13 min=0.02 max=1
// @param gloss float scalar 0.6 min=0 max=1 label="Gloss"
// @param glow float scalar 0 min=0 max=1 label="Lets light through"
// @bump nacre_waves strength=0.5 shade=0
// Nacre: thin layers that shine in pink, green and blue, which wander over the surface and change with the angle it is
// seen from. Its Nacre Waves relief makes the reflections swim. A thin piece may let light through and glow when lit
// from behind (path traced pictures).
Look material(SurfaceInfo info)
{
   float facing = abs(dot(info.normal, surface_ray));
   vec3 q = info.local / scale;
   // the layers follow the growth in long, folded bands
   vec3 fold = vec3(fbm(q * 0.9), fbm(q * 0.9 + 17.0), fbm(q * 0.9 + 31.0)) - 0.5;
   float layers = 2.4 * fbm(q * 0.7 + 2.2 * fold) + 0.35 * noise(q * 5.0 + 6.0 * fold) + 2.2 * (1.0 - facing);
   vec3 share = 0.5 + 0.5 * cos(6.28318530718 * (layers + vec3(0.0, 0.333, 0.667)));
   share = share * share;
   share /= share.x + share.y + share.z;
   vec3 tint = share.x * vec3(1.45, 0.62, 1.02) + share.y * vec3(0.70, 1.28, 0.78) + share.z * vec3(0.55, 0.98, 1.55);
   // the colours are strongest in patches and fade to silver between them
   float patchy = shimmer * mix(0.35, 1.0, smoothstep(0.35, 0.62, fbm(q * 1.3 + 40.0)));
   return Look(color * mix(vec3(1.0), tint, patchy), roughness, gloss, vec3(0.0), glow);
}
