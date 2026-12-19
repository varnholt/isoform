// @node jade
// @name Jade
// @category Materials
// @order 62
// @param light vec3 color 0.14 0.44 0.22 min=0 max=1 label="Pale jade"
// @param deep vec3 color 0.008 0.05 0.025 min=0 max=1 label="Deep green"
// @param scale float length 5 min=0.1 label="Pattern size"
// @param translucency float scalar 0.12 min=0 max=1
Look material(SurfaceInfo info)
{
   // cloudy green stone: dark knots with pale veins, softly translucent
   vec3 q = info.local / scale;
   float cloud = fbm(q * 1.6 + fbm(q * 0.7) * 1.5);
   float veins = pow(1.0 - abs(cloud * 2.0 - 1.0), 5.0);
   float stone = smoothstep(0.28, 0.72, cloud);
   vec3 c = mix(deep, light, clamp(stone * 0.82 + veins * 0.5, 0.0, 1.0));
   float r = 0.09 + 0.13 * (1.0 - cloud);
   return Look(c, r, 0.0, vec3(0.0), translucency * (0.3 + 0.7 * cloud));
}
