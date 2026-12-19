// @node deck_thumbsticks
// @name Deck Thumbstick Caps
// @category Masks
// @order 132
float mask(SurfaceInfo info)
{
   vec3 p = info.local;
   float radius = length(vec2(abs(p.x) - 102.8, p.y - 34.5));
   float cap = 1.0 - smoothstep(7.8, 8.6, radius);
   float top = smoothstep(7.8, 8.5, p.z);
   return cap * top;
}
