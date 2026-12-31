const float GRAIN = 0.35;  // how far the light of a single path is off, about, as a square root

// the light found so far, rgb, and how many of its paths met metal or a relief
vec4 lightAt(ivec2 pixel)
{
   vec4 sum = texelFetch(iChannel0, clamp(pixel, ivec2(0), ivec2(iResolution.xy) - 1), 0);
   float count = max(floor(sum.a), 1.0);
   return vec4(sum.rgb / count, fract(sum.a) * 4096.0 / count);
}

// Even surfaces show their grain most, so while the picture is young they are averaged with what looks the same around
// them. Metal and reliefs keep every detail.
vec3 withoutGrain(ivec2 pixel)
{
   vec4 here = lightAt(pixel);
   if (here.a > 0.02)
   {
      return here.rgb;
   }
   vec3 middle = vec3(0.0);
   float count = 0.0;
   for (int i = 0; i < 25; i++)
   {
      vec4 there = lightAt(pixel + ivec2(i % 5, i / 5) - 2);
      float counted = (there.a > 0.02) ? 0.0 : 1.0;
      middle += there.rgb * counted;
      count += counted;
   }
   middle = sqrt(middle / count);
   float grain = GRAIN / sqrt(max(floor(texelFetch(iChannel0, pixel, 0).a), 1.0));
   vec3 sum = vec3(0.0);
   float weights = 0.0;
   for (int i = 0; i < 225; i++)
   {
      ivec2 offset = ivec2(i % 15, i / 15) - 7;
      vec4 there = lightAt(pixel + offset);
      vec3 apart = (sqrt(there.rgb) - middle) / grain;
      float weight = (there.a > 0.02) ? 0.0 : exp(-0.5 * dot(apart, apart) - float(offset.x * offset.x + offset.y * offset.y) / 40.0);
      sum += there.rgb * weight;
      weights += weight;
   }
   return (weights > 0.0) ? (sum / weights) : here.rgb;
}

void mainImage(out vec4 fragColor, in vec2 fragCoord)
{
   vec2 corner = 2.0 * fragCoord / iResolution.xy - 1.0;
   fragColor = vec4(toDisplay(withoutGrain(ivec2(fragCoord)) * EXPOSURE * (1.0 - VIGNETTE * dot(corner, corner))), 1.0);
}
