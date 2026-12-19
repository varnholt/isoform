// @node deck_led
// @name Deck Status LED
// @category Masks
// @order 160
// Power LED window on the top edge, right of the USB-C port
float mask(SurfaceInfo info)
{
   vec3 p = info.local;
   vec2 q = abs(p.xz - vec2(64.6, -8.5)) - vec2(0.875, 0.75) + 0.55;
   float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - 0.55;
   float led = smoothstep(0.05, -0.05, d) * smoothstep(56.2, 57.2, p.y) * smoothstep(58.0, 57.7, p.y);
   return clamp(led, 0.0, 1.0);
}
