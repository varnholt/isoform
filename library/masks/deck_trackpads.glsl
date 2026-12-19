// @node deck_trackpads
// @name Deck Trackpads
// @category Masks
// @order 125
// Matte touch surfaces on the raised trackpad plates.
float mask_deck_trackpads_rb(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float mask(SurfaceInfo info)
{
   float d = mask_deck_trackpads_rb(vec2(abs(info.local.x) - 105.85, info.local.y - 0.1), vec2(16.2, 16.2), 3.2);
   return smoothstep(0.08, -0.08, d) * smoothstep(0.45, 0.6, info.local.z);
}
