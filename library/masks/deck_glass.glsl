// @node deck_glass
// @name Deck Glass Area
// @category Masks
// @order 110
// Cover glass of the Steam Deck display (rounded rectangle 174 x 106.9 mm), front face only
float mask_deck_glass_rb(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float mask(SurfaceInfo info)
{
   float d = mask_deck_glass_rb(info.local.xy, vec2(87.0, 53.45), 4.0);
   float front = smoothstep(-0.35, -0.15, info.local.z);
   return smoothstep(0.06, -0.06, d) * front;
}
