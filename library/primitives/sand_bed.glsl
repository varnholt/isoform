// @node sand_bed
// @name Sand Bed
// @category Nature
// @order 1200
// @create base(box_length, width)
// @param box_length float length 600 min=1 label="Length"
// @param width float length 600 min=1 label="Width"
// @param depth float length 40 min=0.1 label="Depth"
// @param swell float length 14 min=0 label="Dune height"
// @param swell_size float length 260 min=1 label="Dune size"
// @param ripple float length 1.6 min=0 label="Ripple height"
// @param ripple_gap float length 26 min=0.1 label="Ripple spacing"
// @param pitted float length 2.2 min=0 label="Dimples"
// @param shore float length 0 min=0 label="Slope down after"
// @param slope float scalar 0.09 min=0 max=1 label="Slope"
// Dry beach sand: low dunes, wind ripples that wander and fade, and the soft dimples of old footprints. From "Slope down
// after" on (0: nowhere) it falls along +Y, so a Sea Water shape at a lower height gets a natural waterline. The surface
// lies around z = 0.
float sdf(vec3 p)
{
   vec2 side = abs(p.xy) - 0.5 * vec2(box_length, width);
   float around = max(side.x, side.y);
   float fall = (shore > 0.0) ? (slope * max(0.5 * width - shore, 0.0)) : 0.0;
   float highest = swell + ripple + pitted;
   float below = -depth - fall - 2.0 * highest - p.z;
   // far above the sand its exact shape does not matter
   float drop = (shore > 0.0) ? (slope * max(p.y - shore, 0.0)) : 0.0;
   float above = p.z + drop - highest;
   float edge = max(around, below);
   if (above > 2.0 * highest)
   {
      return max(0.9 * above, edge);
   }
   vec2 q = p.xy / swell_size;
   float dune = noise(vec3(q, 1.0)) + 0.4 * noise(vec3(q * 2.3, 5.0)) - 0.7;
   // ripples: steep on the lee side, bent by the dunes, missing in patches
   float bend = 2.6 * noise(vec3(p.xy / (5.0 * ripple_gap), 9.0)) + 0.5 * noise(vec3(p.xy / (1.6 * ripple_gap), 3.0));
   float phase = fract((p.y + 0.35 * p.x) / ripple_gap + bend);
   float wave = smoothstep(0.0, 0.68, phase) * (1.0 - smoothstep(0.68, 1.0, phase));
   float patches = smoothstep(0.35, 0.65, noise(vec3(p.xy / (9.0 * ripple_gap), 21.0)));
   float dimple = noise(vec3(p.xy / 34.0, 31.0));
   float lumps = noise(vec3(p.xy / 9.0, 41.0));
   float h = swell * dune + ripple * patches * wave - pitted * smoothstep(0.45, 0.85, dimple) * 2.0 + 0.35 * pitted * lumps;
   return max(0.7 * (p.z + drop - h), edge);
}
