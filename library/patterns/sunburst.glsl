// @node sunburst
// @name Sunburst
// @category Patterns
// @order 31
// @param grain float length 0.5 min=0.01 label="Grain"
// @param swirl float scalar 0 min=-3 max=3 label="Swirl"
// @param circles bool scalar 0 label="Circles instead of rays"
// Fine brushing in rays from the shape's Z axis, curved into a snail finish by Swirl, or in circles around it: dials,
// ratchet wheels, pan bottoms.
float pattern(SurfaceInfo info)
{
   float r = max(length(info.local.xy), 1e-3);
   if (circles != 0)
   {
      return 0.7 * noise(vec3(r / grain, 3.0, 5.0)) + 0.3 * noise(vec3(r / grain * 2.3, 7.0, 5.0));
   }
   // the rays multiply outwards, so their width stays the grain
   float a = atan(info.local.y, info.local.x) + swirl * log(r);
   float level = floor(log2(r / grain));
   float rays = exp2(level) * 4.0;
   vec2 turn = vec2(cos(a), sin(a)) * rays * 0.35;
   vec2 finer = turn * 2.0;
   float t = fract(log2(r / grain));
   return mix(noise(vec3(turn, 1.0)), noise(vec3(finer, 1.0)), t);
}
