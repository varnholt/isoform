// @node nautilus_flames
// @name Nautilus Flames
// @category Materials
// @order 1110
// @param size float length 100 min=1 label="Shell size"
// @param growth float scalar 3 min=1.5 max=6 label="Growth per turn"
// @param base vec3 color 0.88 0.80 0.68 min=0 max=1 label="Shell"
// @param flame vec3 color 0.36 0.075 0.018 min=0 max=1 label="Flames"
// @param roughness float scalar 0.3 min=0.02 max=1
// @param glow float scalar 0 min=0 max=1 label="Lets light through"
// The outside of a Nautilus Shell: red-brown flames that run from the navel to the rim and fade out towards the lip, over
// fine growth lines. Use the same size and growth as the shape, with the layer's space on Follow modifiers.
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
   float wave = sin(sweep * 13.0 + 3.0 * wobble) + 0.35 * sin(sweep * 26.0 + 5.0 * wobble + 9.0 * across) * smoothstep(0.35, 0.8, across) + 0.9 * (noise(vec3(sweep * 5.0, across * 2.5, side + 11.0)) - 0.5);
   float width = mix(-0.15, 0.25, smoothstep(0.1, 0.9, across));
   float strength = smoothstep(1.7, 2.7, age + 1.1 * (wobble - 0.7));
   float stripes = smoothstep(width, width + 0.16, wave - 1.3 * (1.0 - strength)) * smoothstep(0.03, 0.14, across);
   float lines = noise(vec3(sweep * 90.0, across * 4.0, side));
   float navel = 1.0 - smoothstep(0.05, 0.32, across + 0.12 * wobble);

   vec3 color = base * mix(0.90, 1.05, lines);
   color = mix(color, base * vec3(0.95, 0.62, 0.36), 0.7 * navel);
   color = mix(color, flame * mix(0.75, 1.35, lines) * mix(1.0, 1.5, wobble * 0.5), stripes);
   return Look(color, roughness + 0.12 * lines, 0.0, vec3(0.0), glow * (1.0 - 0.6 * stripes));
}
