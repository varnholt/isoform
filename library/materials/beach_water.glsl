// @node beach_water
// @name Beach Water
// @category Materials
// @order 54
// @param shallow vec3 color 0.25 0.255 0.225 min=0 max=1 label="Shallow"
// @param lagoon vec3 color 0.045 0.165 0.185 min=0 max=1 label="Lagoon"
// @param deep vec3 color 0.006 0.050 0.105 min=0 max=1 label="Deep"
// @param lagoon_at float length 350 min=1 label="Lagoon from the shore"
// @param deep_at float length 2600 min=1 label="Deep from the shore"
// @param foam float scalar 0.7 min=0 max=1 label="Foam"
// @param breaker_at float length 160 label="Breaker from the shore"
// Clear water over white sand: pale at the shore, turquoise in the shallows, blue where it is deep, with lace of foam on
// the breaker and at the edge. For Sea Water, whose shore is at y = 0; use the same breaker distance, with the layer's
// space on Follow modifiers.
Look material(SurfaceInfo info)
{
   vec3 p = info.local;
   float away = p.y + 90.0 * (fbm(vec3(p.x / 260.0, p.y / 420.0, 1.0)) - 0.5);
   vec3 c = mix(shallow, lagoon, smoothstep(0.0, lagoon_at, away));
   c = mix(c, deep, smoothstep(lagoon_at * 1.5, deep_at, away));
   // darker and lighter ground shows through
   c *= mix(0.75, 1.18, fbm(vec3(p.x / 300.0, p.y / 700.0, 8.0)));
   float crest = breaker_at + 70.0 * (noise(vec3(p.x / 420.0, 2.0, 0.5)) - 0.5) + 14.0 * noise(vec3(p.x / 70.0, 6.0, 0.5));
   float strength = smoothstep(0.25, 0.6, noise(vec3(p.x / 600.0, 12.0, 0.5)));
   float off = p.y - crest;
   float lace = fbm(vec3(p.xy / 16.0, 3.0));
   float front = (1.0 - smoothstep(-70.0, 8.0, abs(off + 22.0) - 45.0 + 85.0 * lace)) * strength;
   float trail = smoothstep(0.52, 0.62, fbm(vec3(p.x / 40.0, p.y / 24.0, 15.0))) * (1.0 - smoothstep(0.0, 1.2 * breaker_at, abs(off))) * 0.6;
   // the thin lace a spent wave leaves at the edge
   float edge = (1.0 - smoothstep(3.0, 30.0, abs(p.y - 8.0) + 34.0 * fbm(vec3(p.xy / 9.0, 21.0)))) + 0.5 * (1.0 - smoothstep(0.0, 0.05, abs(noise(vec3(p.xy / 24.0, 5.0)) - 0.5))) * (1.0 - smoothstep(20.0, 170.0, p.y));
   float white = clamp(foam * (1.5 * front + trail + 1.1 * edge), 0.0, 1.0);
   c = mix(c, vec3(0.78, 0.81, 0.81), white);
   return Look(c, mix(0.06, 0.7, white), 0.0, vec3(0.0), 0.0);
}
