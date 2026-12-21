// @node patina
// @name Aged Copper
// @category Materials
// @order 65
// @param metal vec3 color 0.78 0.42 0.22 min=0 max=1 label="Copper colour"
// @param patina vec3 color 0.2 0.52 0.46 min=0 max=1 label="Patina colour"
// @param coverage float scalar 0.45 min=0 max=1 label="Patina coverage"
// @param scale float length 7 min=0.1 label="Pattern size"
Look material(SurfaceInfo info)
{
   // patches of green patina over polished copper, rougher where the patina sits
   vec3 q = info.local / scale;
   float t = fbm(q) * 0.75 + fbm(q * 3.0) * 0.25;
   float m = smoothstep(1.0 - coverage - 0.06, 1.0 - coverage + 0.06, t);
   vec3 c = mix(metal, patina, m) * (0.92 + 0.16 * noise(q * 2.0));
   return Look(c, mix(0.28, 0.9, m), mix(1.0, 0.0, m), vec3(0.0), 0.0);
}
