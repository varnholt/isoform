// Editor viewport: puts a smoothing sample shaded for the listed pixels (see refinementlist.glsl) back into the scene
// image. Drawn with the stencil test on and blending into the running average. Needs a #version line in front.

layout(binding = 0) uniform sampler2D u_listed_color;  // the sample's colours, in list order, row by row
layout(binding = 1) uniform usampler2D u_index;        // per pixel: its place in the list

layout(location = 0) out vec4 out_color;

void main()
{
   int index = int(texelFetch(u_index, ivec2(gl_FragCoord.xy), 0).r);
   int width = textureSize(u_listed_color, 0).x;
   out_color = texelFetch(u_listed_color, ivec2(index % width, index / width), 0);
}
