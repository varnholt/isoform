// @node red_sandstone
// @name Red Sandstone
// @category Materials
// @order 53
// @param color vec3 color 0.40 0.080 0.034 min=0 max=1 label="Stone"
// @param pale vec3 color 0.58 0.25 0.12 min=0 max=1 label="Pale layers"
// @param crust vec3 color 0.13 0.045 0.03 min=0 max=1 label="Dark crust"
// @param layer float length 14 min=0.5 label="Layer height"
// @param dust float scalar 0.35 min=0 max=1 label="Sand on top"
// Iron-red sandstone of the Kimberley coast: layers from ochre to rust, a dark weathered crust in patches and pale sand
// caught on the ledges. Use the same layer height as the Sandstone Block, with the layer's space on Follow modifiers.
Look material(SurfaceInfo info)
{
   vec3 p = info.local;
   vec3 q = p / layer;
   float bed = q.z + 0.10 * q.x + 0.6 * noise(q * 0.25);
   float band = noise(vec3(bed * 1.3, 2.5, 0.5));
   float fine = noise(vec3(bed * 6.0, q.xy * 0.3));
   vec3 c = mix(color, pale, smoothstep(0.45, 0.85, band) * 0.8);
   c *= mix(0.75, 1.2, fine) * mix(0.7, 1.25, fbm(q * 0.6 + 5.0));
   c = mix(c, color * vec3(1.25, 1.05, 0.70), 0.5 * smoothstep(0.5, 0.75, fbm(q * 0.35 + 30.0)));
   float dark = smoothstep(0.52, 0.70, fbm(q * 0.45 + 12.0)) * smoothstep(-0.2, 0.6, info.normal.z);
   c = mix(c, crust * mix(0.7, 1.5, noise(q * 5.0)), 0.75 * dark);
   float speck = surfaceHash(floor(p / 0.9));
   c *= mix(0.82, 1.15, speck);
   float ledge = smoothstep(0.70, 0.95, info.normal.z + 0.35 * (fbm(q * 1.2) - 0.5)) * smoothstep(0.42, 0.62, fbm(q * 0.8 + 70.0));
   c = mix(c, vec3(0.68, 0.55, 0.42) * mix(0.8, 1.1, speck), dust * ledge);
   return Look(c, 0.9, 0.0, vec3(0.0), 0.0);
}
