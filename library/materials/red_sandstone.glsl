// @node red_sandstone
// @name Red Sandstone
// @category Materials
// @order 53
// @param color vec3 color 0.215 0.072 0.043 min=0 max=1 label="Broken stone"
// @param pale vec3 color 0.34 0.20 0.145 min=0 max=1 label="Pale layers"
// @param weathered vec3 color 0.36 0.29 0.255 min=0 max=1 label="Weathered top"
// @param crust vec3 color 0.060 0.036 0.030 min=0 max=1 label="Dark crust"
// @param layer float length 14 min=0.5 label="Layer height"
// Red sandstone of the Kimberley coast, its colours measured on photos: rust where it broke, bleached grey-pink on the
// weathered top, thin paler and darker layers and a dark crust in patches. Use the same layer height as the Sandstone Block,
// with the layer's space on Follow modifiers.
Look material(SurfaceInfo info)
{
   vec3 p = info.local;
   vec3 q = p / layer;
   float bed = q.z + 0.13 * q.x - 0.06 * q.y + 0.5 * noise(q * 0.2);
   float band = noise(vec3(bed * 1.1, 2.5, 0.5));
   float fine = noise(vec3(bed * 7.0, q.xy * 0.15));
   vec3 c = mix(color, pale, 0.40 * smoothstep(0.55, 0.80, band));
   c *= mix(0.90, 1.07, fine) * mix(0.72, 1.28, fbm(q * 0.35 + 5.0)) * mix(0.90, 1.08, fbm(q * 2.5));
   // ochre stains, and dark streaks where water runs down
   c = mix(c, vec3(0.30, 0.135, 0.062), 0.55 * smoothstep(0.50, 0.72, fbm(q * 0.28 + 21.0)));
   float streak = smoothstep(0.52, 0.72, fbm(vec3(q.xy * 1.1, q.z * 0.10) + 60.0)) * (1.0 - smoothstep(0.3, 0.7, abs(info.normal.z)));
   c = mix(c, crust, 0.60 * streak);
   // rain and salt bleach what faces up; the crust grows in patches on old faces
   float up = smoothstep(0.25, 0.85, info.normal.z + 0.5 * (fbm(q * 0.5 + 40.0) - 0.5));
   c = mix(c, weathered * mix(0.75, 1.15, fbm(q * 1.7)), 0.85 * up);
   float dark = smoothstep(0.50, 0.66, fbm(q * 0.38 + 12.0));
   c = mix(c, crust * mix(0.7, 1.5, noise(q * 4.0)), 0.65 * dark);
   c *= mix(0.80, 1.16, noise(p / 0.7)) * mix(0.90, 1.08, surfaceHash(floor(p / 0.5)));
   return Look(c, 0.95, 0.0, vec3(0.0), 0.0);
}
