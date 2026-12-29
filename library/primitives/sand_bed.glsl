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
// @param litter float scalar 0.5 min=0 max=1 label="Shell grit"
// @param drift_a vec3 length 0 0 0 label="Drift 1: X, Y, radius"
// @param drift_b vec3 length 0 0 0 label="Drift 2: X, Y, radius"
// @param drift_height float length 20 min=0 label="Drift height"
// @param shore float length 0 min=0 label="Slope down after"
// @param slope float scalar 0.09 min=0 max=1 label="Slope"
// Dry beach sand: low dunes, wind ripples that wander and fade, and the soft dimples of old footprints. From "Slope down
// after" on (0: nowhere) it falls along +Y, so a Sea Water shape at a lower height gets a natural waterline. The surface
// lies around z = 0. Shell grit scatters bits of shell and small stones over it; Beach Sand gives each its own colour (their
// surface part is 2 to 3, the sand's is 1). The drifts heap sand up where something lies in it.
// the bits of one size: distance to the nearest, and its number, 0..1; q is the place on the sand and the height over it
vec2 sandBits(vec3 q, float gap, float share, float salt)
{
   vec2 nearest = vec2(1e5, 0.0);
   vec2 base = floor(q.xy / gap - 0.5);
   for (int i = 0; i < 4; i++)
   {
      vec2 cell = base + vec2(i & 1, i >> 1);
      vec3 r = fract(sin(vec3(dot(cell, vec2(127.1, 311.7)), dot(cell, vec2(269.5, 183.3)), dot(cell, vec2(419.2, 371.9))) + salt) * 43758.5453);
      float crowd = noise(vec3(cell * gap / 95.0, salt));
      if (r.z > share * smoothstep(0.30, 0.75, crowd) * 1.6)
      {
         continue;
      }
      vec3 own = fract(r.yzx * 91.7 + r.zxy * 37.3);
      vec3 c = q - vec3((cell + 0.5 + 0.36 * (r.xy - 0.5) * 2.0) * gap, 0.0);
      float turn = 6.28318 * own.x;
      c.xy = mat2(cos(turn), -sin(turn), sin(turn), cos(turn)) * c.xy;
      c.z += c.x * (own.y - 0.5);  // tilted, one end in the sand
      float s = gap * mix(0.10, 0.30, own.z * own.z);
      vec3 radii = s * vec3(1.0, mix(0.45, 0.95, own.y), mix(0.22, 0.6, own.x));
      float k = length(c / radii);
      float d = k * (k - 1.0) / max(length(c / (radii * radii)), 1e-4);
      d = max(d, dot(c.xy, vec2(0.8, 0.6)) - 0.55 * s);  // snapped off on one side
      nearest = (d < nearest.x) ? vec2(d, own.y) : nearest;
   }
   return nearest;
}

float sdf(vec3 p)
{
   vec2 side = abs(p.xy) - 0.5 * vec2(box_length, width);
   float around = max(side.x, side.y);
   float fall = (shore > 0.0) ? (slope * max(0.5 * width - shore, 0.0)) : 0.0;
   float highest = swell + ripple + pitted + ((max(drift_a.z, drift_b.z) > 0.0) ? drift_height : 0.0);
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
   // sand blown up against things: uneven mounds that run out softly
   vec2 near_drift = vec2(length((p.xy - drift_a.xy) * vec2(0.75, 1.0)) / max(drift_a.z, 1e-3), length((p.xy - drift_b.xy) * vec2(0.75, 1.0)) / max(drift_b.z, 1e-3));
   near_drift += 0.35 * (noise(vec3(p.xy / 45.0, 51.0)) - 0.5);
   vec2 mound = (1.0 - smoothstep(0.0, 1.0, near_drift)) * step(vec2(1e-3), vec2(drift_a.z, drift_b.z));
   h += drift_height * max(mound.x, mound.y);
   float over = p.z + drop - h;
   float d = 0.7 * over;
   surface_part = 1.0;
   if (litter > 0.0)
   {
      if (over > 14.0)
      {
         return max(0.7 * (over - 7.0), edge);
      }
      vec3 q = vec3(p.xy, over);
      vec2 large = sandBits(q, 27.0, 0.35 * litter, 3.0);
      vec2 small = sandBits(q, 8.0, 0.55 * litter, 11.0);
      vec2 bit = (large.x < small.x) ? large : small;
      bit.x *= 0.6;
      if (bit.x < d)
      {
         d = bit.x;
         surface_part = 2.0 + 0.98 * bit.y;
      }
      d = min(d, max(1.2, 0.5 * over));  // bits in the next cells
   }
   return max(d, edge);
}
