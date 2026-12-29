// @node nautilus_flames
// @name Nautilus Flames
// @category Materials
// @order 1110
// @param size float length 100 min=1 label="Shell size"
// @param growth float scalar 3 min=1.5 max=6 label="Growth per turn"
// @param base vec3 color 0.88 0.80 0.68 min=0 max=1 label="Shell"
// @param flame vec3 color 0.33 0.060 0.014 min=0 max=1 label="Flames"
// @param roughness float scalar 0.09 min=0.02 max=1
// @param worn float scalar 0 min=0 max=1 label="Worn"
// @param glow float scalar 0 min=0 max=1 label="Lets light through"
// The outside of a Nautilus Shell: red-brown flames that run from the navel to the rim and fade out towards the lip, over
// fine growth lines. Worn: the surf has rubbed the colour off in chalky patches, scratched it and left dirt in the pits.
// Use the same size and growth as the shape, with the layer's space on Follow modifiers.
Look material(SurfaceInfo info)
{
   vec3 p = info.local;
   float r = max(length(p.xy), 1e-3);
   float rate = log(growth) / 6.28318530718;
   float lip = 19.094;
   float turn = atan(p.y, p.x) + 18.849555922;
   // the outermost turn at this angle, unless the point lies behind the lip
   turn -= (turn > lip + 0.25) ? 6.28318530718 : 0.0;
   float across = clamp(r / (size * exp(rate * (turn - lip))), 0.0, 1.0);  // 0 at the navel, 1 at the rim
   float age = lip - turn;

   float side = (p.z < 0.0) ? 0.0 : 7.0;
   float sweep = turn - 0.55 * across * across;  // the growth lines swing back towards the rim
   float wobble = noise(vec3(sweep * 3.0, across * 5.0, side)) + 0.45 * noise(vec3(sweep * 11.0, across * 17.0, side + 3.0));
   // flames: about 24 to a turn, zigzagging and joining each other, wide at the rim and thinning out towards the navel
   float place = sweep * 24.0 / 6.28318530718 + 0.55 * (noise(vec3(sweep * 4.0, across * 7.0, side + 5.0)) - 0.5) +
                 0.30 * (noise(vec3(sweep * 13.0, across * 21.0, side + 9.0)) - 0.5);
   float number = floor(place);
   float own = fract(sin((number + side) * 41.37) * 43758.5453);
   float from_middle = abs(place - number - 0.5);
   // every second flame splits near the rim, and each ends at its own distance from the navel
   float split = (own > 0.45) ? 0.13 * smoothstep(0.55, 0.95, across) : 0.0;
   from_middle = abs(from_middle - split);
   float strength = smoothstep(0.75, 2.3, age + 0.9 * (own - 0.5) + 0.8 * (1.0 - across));
   float width = mix(0.10, 0.30, smoothstep(0.1, 0.8, across)) * mix(0.75, 1.15, own) * strength - 0.35 * split;
   float ragged = 0.05 * (noise(vec3(sweep * 40.0, across * 30.0, side)) - 0.5);
   float stripes = (1.0 - smoothstep(width - 0.03, width + 0.03, from_middle + ragged)) * smoothstep(0.05 + 0.12 * own, 0.12 + 0.14 * own, across) *
                   smoothstep(0.0, 0.25, strength);
   float lines = noise(vec3(sweep * 90.0, across * 4.0, side));
   float navel = 1.0 - smoothstep(0.05, 0.32, across + 0.12 * wobble);

   vec3 color = base * mix(0.90, 1.05, lines);
   color = mix(color, base * vec3(0.95, 0.62, 0.36), 0.7 * navel);
   color = mix(color, flame * mix(0.75, 1.35, lines) * mix(1.0, 1.5, wobble * 0.5), stripes);
   if (worn > 0.0)
   {
      vec3 w = p * 100.0 / size;
      float rubbed = smoothstep(0.62 - 0.22 * worn, 0.74 - 0.18 * worn, fbm(w / 21.0 + 3.0) + 0.16 * (noise(w * 1.1) - 0.5));
      color = mix(color, vec3(0.62, 0.58, 0.51) * mix(0.8, 1.05, noise(w * 0.9)), worn * rubbed * 0.85);
      float scratch = smoothstep(0.90, 0.97, noise(vec3(dot(w, vec3(0.5, 0.8, 0.3)) * 2.2, dot(w, vec3(0.8, -0.5, 0.2)) * 0.09, 4.0)));
      color = mix(color, vec3(0.66, 0.62, 0.55), 0.6 * worn * scratch);
      float dirt = smoothstep(0.50, 0.75, fbm(w / 13.0 + 50.0)) * mix(0.3, 1.0, noise(w * 0.7)) + 0.9 * smoothstep(0.30, 0.0, across);
      float pits = smoothstep(0.80, 0.86, noise(w * 0.85 + 11.0)) * smoothstep(0.45, 0.6, fbm(w / 17.0 + 80.0));
      color *= mix(vec3(1.0), vec3(0.62, 0.52, 0.39), clamp(worn * (0.65 * dirt + 0.9 * pits), 0.0, 1.0));
      lines += 6.0 * worn * rubbed;
   }
   return Look(color, min(roughness + 0.04 * lines, 0.95), 0.0, vec3(0.0), glow * (1.0 - 0.6 * stripes));
}
