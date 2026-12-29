// @node sea_water
// @name Sea Water
// @category Nature
// @order 1202
// @create base(box_length, width)
// @param box_length float length 2000 min=1 label="Length"
// @param width float length 1000 min=1 label="Width"
// @param depth float length 40 min=0.1 label="Depth"
// @param waves float length 5 min=0 label="Wave height"
// @param wave_gap float length 90 min=1 label="Wave spacing"
// @param breaker float length 12 min=0 label="Breaker height"
// @param breaker_at float length 160 label="Breaker from the shore"
// The sea at a beach. The shore is the edge at y = 0; from there it reaches along +Y, with small choppy waves and one low
// breaker that runs along the shore. The still water lies at z = 0. For the Beach Water material.
float sdf(vec3 p)
{
   vec3 middle = vec3(0.0, 0.5 * width, 0.0);
   vec2 side = abs(p.xy - middle.xy) - 0.5 * vec2(box_length, width);
   float highest = waves + breaker;
   float above = p.z - highest;
   float edge = max(max(side.x, side.y), -depth - p.z);
   if (above > highest)
   {
      return max(above, edge);
   }
   vec2 q = p.xy / wave_gap;
   float calm = smoothstep(0.0, 1.5 * wave_gap, p.y);
   float chop = noise(vec3(q * vec2(0.55, 1.5), 1.0)) + 0.5 * noise(vec3(q * vec2(1.4, 3.1) + 7.0, 4.0)) +
                0.22 * noise(vec3(q * vec2(4.0, 7.0), 9.0)) - 0.86;
   // the breaker wanders along the shore: steep towards the beach, a long back towards the sea
   float off = p.y - breaker_at - 70.0 * (noise(vec3(p.x / 420.0, 2.0, 0.5)) - 0.5) - 14.0 * noise(vec3(p.x / 70.0, 6.0, 0.5));
   float swell = exp(-off * off / (((off < 0.0) ? 9.0 : 60.0) * breaker * breaker + 1.0));
   float strength = smoothstep(0.25, 0.6, noise(vec3(p.x / 600.0, 12.0, 0.5)));
   return max(0.65 * (p.z - waves * calm * chop - breaker * strength * swell), edge);
}
