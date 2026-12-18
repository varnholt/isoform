// @node concrete
// @name Concrete
// @category Materials
// @order 50
// @param color vec3 color 0.55 0.54 0.52 min=0 max=1 label="Colour"
// @param variation float scalar 0.4 min=0 max=1
// @param scale float length 8 min=0.1 label="Pattern size"
Look material(SurfaceInfo info)
{
   vec3 q = info.local / scale;
   float cloud = fbm(q);
   float pores = smoothstep(0.78, 0.82, noise(q * 9.0));
   vec3 c = color * (1.0 + variation * (cloud - 0.5)) * (1.0 - 0.5 * pores);
   return Look(c, 0.9, 0.0, vec3(0.0), 0.0);
}
