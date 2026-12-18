// @node wood
// @name Wood
// @category Materials
// @order 40
// @param light vec3 color 0.72 0.5 0.3 min=0 max=1 label="Light colour"
// @param dark vec3 color 0.42 0.25 0.12 min=0 max=1 label="Dark colour"
// @param ring_spacing float length 3 min=0.1 label="Ring spacing"
// @param waviness float scalar 0.5 min=0 max=2
// @param roughness float scalar 0.6 min=0 max=1
Look material(SurfaceInfo info)
{
   // year rings around the shape's Z axis, pushed around by noise so they are not perfect circles
   vec3 q = info.local;
   float wobble = waviness * ring_spacing * (fbm(q * vec3(0.08, 0.08, 0.02)) - 0.5) * 4.0;
   float ring = fract((length(q.xy) + wobble) / ring_spacing);
   float t = smoothstep(0.0, 0.25, ring) * (1.0 - smoothstep(0.6, 1.0, ring));
   float grain = noise(q * vec3(3.0, 3.0, 0.15));
   vec3 c = mix(dark, light, t) * (0.9 + 0.2 * grain);
   return Look(c, roughness, 0.0, vec3(0.0), 0.0);
}
