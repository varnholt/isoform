// Editor viewport: which pixels of a still view more smoothing samples can still change (see RefinementMask).
// Needs a #version line in front.
//
// Stage 0, after the first sample: inside a part the samples of a pixel all see about the same colour, so its first
// sample is already the average; only where a neighbour shows another object or a clearly different colour (edges,
// shadow borders, highlights, what shows through glass) does smoothing change anything. Those pixels pass and get
// marked; the others are discarded.
// Stage 1, after a few samples: where the samples so far came out like the first one in a pixel and all its
// neighbours, and no strong edge or second object is next to it, no edge runs through it after all (a soft colour
// change across a surface, say). It passes and gets unmarked; the other pixels are discarded and stay marked. Pixels
// that look through glass stay marked.
// Stage 2, after some more samples: the pixels that look through glass get unmarked. They are the costliest to shade,
// and the samples they had already smooth what shows through.

layout(binding = 0) uniform sampler2D u_scene_color;  // stage 0: the first sample; later: the average so far
layout(binding = 1) uniform sampler2D u_scene_pick;   // the first sample's: x object id (-1 for none), z 1 for glass
layout(binding = 2) uniform sampler2D u_first_color;  // stage 1: the first sample

uniform int u_stage;

// a difference between neighbours, per colour channel on the display scale (0..1), below which the steps of an
// unsmoothed edge do not show
const float EDGE_STEP = 0.03;
// how far the average may drift from the first sample, per channel, for a pixel to count as settled: one 8-bit step
const float SETTLED_STEP = 1.0 / 255.0;
// an edge this strong, or between two objects, stays marked anyway: the few samples so far can all miss it in both
// pixels beside it, and then it would stay jagged
const float STRONG_EDGE_STEP = 0.1;

float largestChannel(vec3 v)
{
   return max(v.r, max(v.g, v.b));
}

void main()
{
   ivec2 pixel = ivec2(gl_FragCoord.xy);
   vec3 color = texelFetch(u_scene_color, pixel, 0).rgb;
   ivec2 last = textureSize(u_scene_pick, 0) - 1;
   vec4 pick = texelFetch(u_scene_pick, pixel, 0);
   if (u_stage == 2)
   {
      if (pick.z < 0.5)
      {
         discard;
      }
      return;
   }
   if (u_stage == 1)
   {
      if (pick.z > 0.5)
      {
         discard;
      }
      vec3 first = texelFetch(u_first_color, pixel, 0).rgb;
      for (int y = -1; y <= 1; y++)
      {
         for (int x = -1; x <= 1; x++)
         {
            ivec2 neighbour = clamp(pixel + ivec2(x, y), ivec2(0), last);
            vec3 neighbour_first = texelFetch(u_first_color, neighbour, 0).rgb;
            if ((texelFetch(u_scene_pick, neighbour, 0).x != pick.x) || (largestChannel(abs(neighbour_first - first)) > STRONG_EDGE_STEP) ||
                (largestChannel(abs(texelFetch(u_scene_color, neighbour, 0).rgb - neighbour_first)) > SETTLED_STEP))
            {
               discard;
            }
         }
      }
      return;
   }
   float id = pick.x;
   for (int y = -1; y <= 1; y++)
   {
      for (int x = -1; x <= 1; x++)
      {
         ivec2 neighbour = clamp(pixel + ivec2(x, y), ivec2(0), last);
         if ((texelFetch(u_scene_pick, neighbour, 0).x != id) ||
             (largestChannel(abs(texelFetch(u_scene_color, neighbour, 0).rgb - color)) > EDGE_STEP))
         {
            return;
         }
      }
   }
   discard;
}
