// @node deck_back_screws
// @name Rear Screw Heads
// @category Masks
// @order 151
float mask(SurfaceInfo info)
{
   vec2 p = info.local.xy;
   float screws = 1e9;
   screws = min(screws, length(p - vec2(97.0, 52.0)) - 1.4);
   screws = min(screws, length(p - vec2(-97.0, 52.0)) - 1.4);
   screws = min(screws, length(p - vec2(27.0, 40.0)) - 1.4);
   screws = min(screws, length(p - vec2(-27.0, 40.0)) - 1.4);
   screws = min(screws, length(p - vec2(108.0, -48.5)) - 1.4);
   screws = min(screws, length(p - vec2(-108.0, -48.5)) - 1.4);
   screws = min(screws, length(p - vec2(28.0, -51.0)) - 1.4);
   screws = min(screws, length(p - vec2(-28.0, -51.0)) - 1.4);
   float back = 1.0 - smoothstep(-19.8, -18.2, info.local.z);
   return smoothstep(0.12, -0.12, screws) * back;
}
