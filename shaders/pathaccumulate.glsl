// Noise removal for high quality pictures, step 1: adds one pass of light paths (pathtrace.glsl) to the sums of its half
// of the passes, with its square, from which the next step learns how noisy each pixel is. Drawn with adding blending.
// Needs a #version line in front.

layout(binding = 0) uniform sampler2D u_pass_light;  // rgb: linear light, a: 1 for a counted path

layout(location = 0) out vec4 out_sum;
layout(location = 1) out vec4 out_squares;

void main()
{
   vec4 light = texelFetch(u_pass_light, ivec2(gl_FragCoord.xy), 0);
   out_sum = light;
   out_squares = vec4(light.rgb * light.rgb, 0.0);
}
