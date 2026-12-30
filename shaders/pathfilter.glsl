// Noise removal for high quality pictures, step 3: averages each pixel with those around it that show the same thing.
// Two pixels show the same when the small patches around them differ by no more than their noise explains (non-local
// means) and their surfaces agree in direction, colour and distance. The more passes a picture has, the less its noise
// explains, so fewer pixels are averaged and the result closes in on the unfiltered picture.
//
// The passes come in two halves. Each half is averaged with the weights found in the other one, so a pixel is not
// chosen for the very noise it would bring along (Rousselle et al. 2012). Needs a #version line in front.

layout(binding = 0) uniform sampler2D u_even_sum;
layout(binding = 1) uniform sampler2D u_odd_sum;
layout(binding = 2) uniform sampler2D u_even;  // see pathfilterinput.glsl
layout(binding = 3) uniform sampler2D u_odd;
layout(binding = 4) uniform sampler2D u_normals;  // see PATH_FEATURES in pathtrace.glsl; summed over the passes
layout(binding = 5) uniform sampler2D u_colors;
layout(binding = 6) uniform sampler2D u_depths;

layout(location = 0) out vec4 out_light;

const int REACH = 8;  // pixels to each side that are looked at
const int PATCH_REACH = 2;
const float NOISE_SHARE = 0.45;    // how much of the expected noise still counts as the same
const float FEATURE_SHARE = 0.6;
const float LEAST_NORMAL = 0.01;   // differences (squared) that never matter
const float LEAST_COLOR = 0.0004;
const float LEAST_DEPTH = 0.00002;
const float NO_MATCH = 9.0;        // a weight of exp(-9) adds nothing

struct Features
{
   vec3 normal;
   vec3 color;
   float depth;     // logarithm of the distance
   vec3 variances;  // of the three
};

Features featuresAt(ivec2 pixel)
{
   vec3 normal = texelFetch(u_normals, pixel, 0).xyz;
   vec4 color = texelFetch(u_colors, pixel, 0);
   vec3 depth = texelFetch(u_depths, pixel, 0).xyz;
   float count = depth.z;
   Features f;
   f.normal = normal / count;
   f.color = color.rgb / count;
   f.depth = depth.x / count;
   f.variances = max(vec3(1.0 - dot(f.normal, f.normal), color.a / count - dot(f.color, f.color), depth.y / count - f.depth * f.depth), 0.0) / count;
   return f;
}

float differenceBeyondNoise(float squared, float variance, float other_variance, float least)
{
   float noise = variance + min(variance, other_variance);
   return (squared - noise) / (FEATURE_SHARE * FEATURE_SHARE * max(least, variance + other_variance));
}

float featureDifference(Features here, Features there, float expected_depth_step)
{
   vec3 normal = there.normal - here.normal;
   vec3 color = there.color - here.color;
   float depth = there.depth - here.depth - expected_depth_step;
   float steepness = expected_depth_step * expected_depth_step;
   float difference = differenceBeyondNoise(dot(normal, normal), here.variances.x, there.variances.x, LEAST_NORMAL);
   difference = max(difference, differenceBeyondNoise(dot(color, color), here.variances.y, there.variances.y, LEAST_COLOR));
   return max(difference, differenceBeyondNoise(depth * depth, here.variances.z, there.variances.z, LEAST_DEPTH + steepness));
}

float patchDifference(sampler2D compared, ivec2 here, ivec2 there, ivec2 last)
{
   float difference = 0.0;
   for (int y = -PATCH_REACH; y <= PATCH_REACH; y++)
   {
      for (int x = -PATCH_REACH; x <= PATCH_REACH; x++)
      {
         vec4 a = texelFetch(compared, clamp(here + ivec2(x, y), ivec2(0), last), 0);
         vec4 b = texelFetch(compared, clamp(there + ivec2(x, y), ivec2(0), last), 0);
         vec3 d = a.rgb - b.rgb;
         float noise = a.a + min(a.a, b.a);
         difference += (dot(d, d) / 3.0 - noise) / (1.0e-9 + NOISE_SHARE * NOISE_SHARE * (a.a + b.a));
      }
   }
   float side = float(2 * PATCH_REACH + 1);
   return difference / (side * side);
}

// how the distance grows to the next pixel, from the side where it changes less, so an edge does not count as a slope
float depthSlope(ivec2 pixel, ivec2 along, ivec2 last, float depth)
{
   float ahead = featuresAt(min(pixel + along, last)).depth - depth;
   float behind = depth - featuresAt(max(pixel - along, ivec2(0))).depth;
   return (abs(ahead) < abs(behind)) ? ahead : behind;
}

vec3 lightWithoutColor(sampler2D sums, ivec2 pixel, vec3 color)
{
   vec4 sum = texelFetch(sums, pixel, 0);
   return sum.rgb / (max(sum.a, 1.0) * color);
}

void main()
{
   ivec2 here = ivec2(gl_FragCoord.xy);
   ivec2 last = textureSize(u_even_sum, 0) - 1;
   Features own = featuresAt(here);
   vec2 slope = vec2(depthSlope(here, ivec2(1, 0), last, own.depth), depthSlope(here, ivec2(0, 1), last, own.depth));
   vec4 even = vec4(0.0);  // rgb: weighted sum, a: weights
   vec4 odd = vec4(0.0);
   ivec2 first_offset = max(ivec2(-REACH), -here);
   ivec2 last_offset = min(ivec2(REACH), last - here);
   for (int y = first_offset.y; y <= last_offset.y; y++)
   {
      for (int x = first_offset.x; x <= last_offset.x; x++)
      {
         ivec2 there = here + ivec2(x, y);
         Features other = featuresAt(there);
         float difference = featureDifference(own, other, dot(slope, vec2(x, y)));
         if (difference > NO_MATCH)
         {
            continue;
         }
         difference = max(difference, 0.0);
         float even_weight = exp(-max(difference, patchDifference(u_odd, here, there, last)));
         float odd_weight = exp(-max(difference, patchDifference(u_even, here, there, last)));
         even += even_weight * vec4(lightWithoutColor(u_even_sum, there, other.color), 1.0);
         odd += odd_weight * vec4(lightWithoutColor(u_odd_sum, there, other.color), 1.0);
      }
   }
   out_light = vec4(own.color * 0.5 * (even.rgb / even.a + odd.rgb / odd.a), 1.0);
}
