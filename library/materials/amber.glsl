// @node amber
// @name Amber
// @category Materials
// @order 63
// @param light vec3 color 0.95 0.47 0.08 min=0 max=1 label="Light amber"
// @param deep vec3 color 0.32 0.1 0.02 min=0 max=1 label="Deep amber"
// @param scale float length 7 min=0.1 label="Pattern size"
// @param translucency float scalar 0.18 min=0 max=1
// @param glow float scalar 0.6 min=0 max=2 label="Inner glow"
Look material(SurfaceInfo info)
{
   // warm resin with soft swirls and a little inner glow where it catches the light
   vec3 q = info.local / scale;
   float cloud = fbm(q + fbm(q * 1.8) * 0.8);
   float body = smoothstep(0.3, 0.75, cloud);
   vec3 c = mix(deep, light, body);
   return Look(c, 0.08, 0.0, c * (0.1 + 0.45 * pow(cloud, 3.0)) * glow, translucency * (0.35 + 0.65 * body));
}
