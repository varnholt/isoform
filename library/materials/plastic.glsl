// @node plastic
// @name Moulded Plastic
// @category Materials
// @order 35
// @param color vec3 color 0.86 0.88 0.91 min=0 max=1 label="Colour"
// @param roughness float scalar 0.26 min=0 max=1
// @param grain float scalar 0.25 min=0 max=1 label="Mould grain"
// @param scuffs float scalar 0.2 min=0 max=1 label="Scuffs and smudges"
// @param scratches float scalar 0.15 min=0 max=1 label="Hairline scratches"
// @param sheen float scalar 0 min=0 max=1 label="Sheen"
// @param sheen_color vec3 color 1 1 1 min=0 max=1 label="Sheen colour"
Look material(SurfaceInfo info)
{
   // satin moulded plastic: fine texture, faint scuffs and wipe marks that break up the highlight
   float fine = noise(info.local * 3.5);
   float pebble = fbm(info.local * 1.2);
   float scuff = max(fbm(info.local * 0.22) - 0.45, 0.0);
   float wipe = noise(info.local * vec3(0.8, 7.0, 1.4));
   vec3 c = color * (0.93 + 0.10 * fine + 0.06 * grain * (pebble - 0.5));
   float r = roughness + grain * 0.10 * (pebble - 0.5) + scuffs * (0.22 * scuff + 0.05 * (wipe - 0.5));
   // hairline scratches: long thin ridges that cross the surface in a few directions. A pocket or
   // table rubs the rim and the corners of a handheld, so the wear is strongest there and in patches
   vec2 q = abs(info.local.xy) / vec2(41.0, 42.0);
   float rim = 1.0 - smoothstep(0.55, 0.95, max(q.x, q.y));
   float corner = smoothstep(0.35, 0.85, min(q.x, q.y));
   float wear = clamp(rim * (0.55 + 0.9 * corner) + 0.10, 0.0, 1.0);
   float ridgeA = 1.0 - abs(2.0 * noise(info.local * vec3(0.14, 2.0, 0.9)) - 1.0);
   float ridgeB = 1.0 - abs(2.0 * noise(info.local * vec3(2.0, 0.14, 1.1) + vec3(4.3, 1.7, 8.1)) - 1.0);
   float ridgeC = 1.0 - abs(2.0 * noise(info.local * vec3(0.9, 1.3, 4.0) + vec3(9.1, 3.4, 0.7)) - 1.0);
   float hair = pow(clamp(ridgeA, 0.0, 1.0), 28.0) + 0.8 * pow(clamp(ridgeB, 0.0, 1.0), 28.0) + 0.45 * pow(clamp(ridgeC, 0.0, 1.0), 36.0);
   float worn = mix(0.25, 1.0, smoothstep(0.35, 0.72, noise(info.local * 0.10 + vec3(2.7, 5.1, 0.3))));
   float scratch = clamp(hair * worn * scratches * wear, 0.0, 1.0);
   // a scratch turns the satin surface glossier and catches a little light along its line
   c = mix(c, c * 1.70 + vec3(0.030, 0.034, 0.045), scratch * 0.7);
   r = clamp(r - scratch * 0.24, 0.04, 1.0);
   return Look(c, r, 0.0, vec3(0.0), 0.0, sheen, sheen_color);
}
