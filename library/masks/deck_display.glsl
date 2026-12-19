// @node deck_display
// @name Deck Active Display
// @category Masks
// @order 120
// Active LCD panel inside the cover glass (151.7 x 95.2 mm, rounded corners)
float mask_deck_display_rb(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float mask(SurfaceInfo info)
{
   float d = mask_deck_display_rb(info.local.xy, vec2(75.85, 47.6), 1.2);
   float front = smoothstep(-0.35, -0.15, info.local.z);
   return smoothstep(0.06, -0.06, d) * front;
}
