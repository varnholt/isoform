// @node plastic
// @name Moulded Plastic
// @category Materials
// @order 35
// @param color vec3 color 0.86 0.88 0.91 min=0 max=1 label="Colour"
// @param roughness float scalar 0.26 min=0 max=1
// @param grain float scalar 0.25 min=0 max=1 label="Mould grain"
// @param scuffs float scalar 0.2 min=0 max=1 label="Scuffs and smudges"
Look material(SurfaceInfo info)
{
   // satin moulded plastic: fine texture, faint scuffs and wipe marks that break up the highlight
   float fine = noise(info.local * 3.5);
   float pebble = fbm(info.local * 1.2);
   float scuff = max(fbm(info.local * 0.22) - 0.45, 0.0);
   float wipe = noise(info.local * vec3(0.8, 7.0, 1.4));
   vec3 c = color * (0.93 + 0.10 * fine + 0.06 * grain * (pebble - 0.5));
   float r = roughness + grain * 0.10 * (pebble - 0.5) + scuffs * (0.22 * scuff + 0.05 * (wipe - 0.5));
   return Look(c, clamp(r, 0.04, 1.0), 0.0, vec3(0.0), 0.0);
}
