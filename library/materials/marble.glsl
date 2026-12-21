// @node marble
// @name Marble
// @category Materials
// @order 55
// @param stone vec3 color 0.9 0.88 0.84 min=0 max=1 label="Stone colour"
// @param vein vec3 color 0.38 0.36 0.35 min=0 max=1 label="Vein colour"
// @param scale float length 14 min=0.1 label="Pattern size"
// @param veining float scalar 0.55 min=0 max=1 label="Vein strength"
Look material(SurfaceInfo info)
{
   // soft clouding with darker veins that wander along the pattern size
   vec3 q = info.local / scale;
   float cloud = fbm(q * 0.6);
   float bands = abs(sin((q.x + 0.6 * q.y + 0.35 * q.z) * 1.8 + cloud * 5.5));
   float veins = pow(1.0 - bands, 7.0) * veining * 2.2;
   float grain = noise(q * 5.0);
   vec3 c = mix(stone * (0.9 + 0.16 * cloud + 0.04 * grain), vein, clamp(veins, 0.0, 1.0));
   return Look(c, 0.16, 0.0, vec3(0.0), 0.0);
}
