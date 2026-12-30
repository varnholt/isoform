// Noise removal for high quality pictures, step 2: turns the sums of each half of the passes into what the filter
// compares: the light without the surface's own colour (so a texture does not look like noise) on a logarithmic scale
// (so a dark corner counts like a bright one), and how uncertain that value still is. Needs a #version line in front.

layout(binding = 0) uniform sampler2D u_even_sum;
layout(binding = 1) uniform sampler2D u_even_squares;
layout(binding = 2) uniform sampler2D u_odd_sum;
layout(binding = 3) uniform sampler2D u_odd_squares;
layout(binding = 4) uniform sampler2D u_colors;  // see PATH_FEATURES in pathtrace.glsl; summed over the passes
layout(binding = 5) uniform sampler2D u_depths;
uniform float u_exposure;

layout(location = 0) out vec4 out_even;  // rgb: the value to compare, a: its variance
layout(location = 1) out vec4 out_odd;

vec3 ownColor(ivec2 pixel)
{
   return texelFetch(u_colors, pixel, 0).rgb / texelFetch(u_depths, pixel, 0).z;
}

vec3 brightnessOf(vec3 sum, float count, vec3 color)
{
   return u_exposure * sum / (max(count, 1.0) * color);
}

float varianceOf(vec4 sum, vec3 squares, vec3 color)
{
   if (sum.a < 2.0)
   {
      return 1.0;
   }
   vec3 mean = sum.rgb / sum.a;
   vec3 of_mean = max(squares / sum.a - mean * mean, 0.0) / (sum.a - 1.0);
   vec3 slope = (u_exposure / color) / (1.0 + brightnessOf(sum.rgb, sum.a, color));
   return dot(of_mean * slope * slope, vec3(1.0 / 3.0));
}

vec4 compared(sampler2D sums, sampler2D squares, ivec2 pixel)
{
   vec4 sum = texelFetch(sums, pixel, 0);
   // a few paths tell little about how much they vary, so the neighbours' are asked as well
   float variance = 0.0;
   float weights = 0.0;
   ivec2 last = textureSize(sums, 0) - 1;
   for (int y = -1; y <= 1; y++)
   {
      for (int x = -1; x <= 1; x++)
      {
         ivec2 at = clamp(pixel + ivec2(x, y), ivec2(0), last);
         float weight = 1.0 / float((1 + abs(x)) * (1 + abs(y)));
         variance += weight * varianceOf(texelFetch(sums, at, 0), texelFetch(squares, at, 0).rgb, ownColor(at));
         weights += weight;
      }
   }
   return vec4(log(1.0 + brightnessOf(sum.rgb, sum.a, ownColor(pixel))), variance / weights);
}

void main()
{
   ivec2 pixel = ivec2(gl_FragCoord.xy);
   out_even = compared(u_even_sum, u_even_squares, pixel);
   out_odd = compared(u_odd_sum, u_odd_squares, pixel);
}
