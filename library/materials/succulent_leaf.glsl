// @node succulent_leaf
// @name Succulent Leaf
// @category Materials
// @order 75
// @param color vec3 color 0.22 0.40 0.32 min=0 max=1 label="Leaf"
// @param young vec3 color 0.36 0.52 0.30 min=0 max=1 label="Young leaves"
// @param tip vec3 color 0.62 0.07 0.13 min=0 max=1 label="Tips and rims"
// @param bloom float scalar 0.5 min=0 max=1 label="Powder"
// @param glow float scalar 0.25 min=0 max=1 label="Lets light through"
// @param size float length 60 min=1 label="Plant radius"
// Fleshy leaves under a pale powder that rubs off here and there, blushing at tips and rims. For the Succulent shape.
Look material(SurfaceInfo info)
{
   float leaf = floor(surface_part);
   float rim = clamp(fract(surface_part) / 0.98, 0.0, 1.0);
   float own = fract(sin(leaf * 78.233) * 43758.5453);
   vec3 q = info.local * (60.0 / size);
   vec3 flesh = mix(young, color, smoothstep(2.0, 24.0, leaf)) * mix(0.82, 1.15, own);
   flesh *= mix(0.88, 1.08, fbm(q * 0.35 + own * 9.0));
   float blush = clamp(rim * mix(0.8, 1.25, own) + 0.25 * (fbm(q * 0.8) - 0.5) * smoothstep(0.02, 0.4, rim), 0.0, 1.0);
   flesh = mix(flesh, tip, blush);
   // the powder: even over the leaf, worn thin in soft patches, with a fine grain
   float worn = smoothstep(0.38, 0.68, fbm(q * 0.28 + 31.0 + own * 5.0));
   float powder = bloom * mix(1.0, 0.45, worn) * mix(0.85, 1.0, noise(q * 9.0));
   flesh = mix(flesh, vec3(0.62, 0.70, 0.70), 0.42 * powder);
   return Look(flesh, mix(0.42, 0.75, powder), 0.0, vec3(0.0), glow);
}
