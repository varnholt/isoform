// @node deck_logo
// @name Deck Back Logo
// @category Masks
// @order 170
// Embossed VALVE wordmark on the back panel, inside its shallow recess
float mask_deck_logo_seg(vec2 p, vec2 a, vec2 b)
{
   vec2 pa = p - a;
   vec2 ba = b - a;
   float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
   return length(pa - ba * h);
}

float mask(SurfaceInfo info)
{
   vec3 p = info.local;
   float back = smoothstep(-18.9, -18.84, p.z) * smoothstep(-18.62, -18.72, p.z);
   if (back <= 0.0)
   {
      return 0.0;
   }
   const float T = 0.42;
   float d = 1e9;
   // V
   vec2 q = p.xy - vec2(-12.4, 0.0);
   d = min(d, mask_deck_logo_seg(q, vec2(-1.9, 3.4), vec2(0.0, -3.4)) - T);
   d = min(d, mask_deck_logo_seg(q, vec2(1.9, 3.4), vec2(0.0, -3.4)) - T);
   // A
   q = p.xy - vec2(-6.2, 0.0);
   d = min(d, mask_deck_logo_seg(q, vec2(-1.9, -3.4), vec2(0.0, 3.4)) - T);
   d = min(d, mask_deck_logo_seg(q, vec2(1.9, -3.4), vec2(0.0, 3.4)) - T);
   d = min(d, mask_deck_logo_seg(q, vec2(-1.15, -0.55), vec2(1.15, -0.55)) - T);
   // L
   q = p.xy - vec2(0.0, 0.0);
   d = min(d, mask_deck_logo_seg(q, vec2(-1.55, 3.4), vec2(-1.55, -3.4)) - T);
   d = min(d, mask_deck_logo_seg(q, vec2(-1.55, -3.4), vec2(1.7, -3.4)) - T);
   // V
   q = p.xy - vec2(6.2, 0.0);
   d = min(d, mask_deck_logo_seg(q, vec2(-1.9, 3.4), vec2(0.0, -3.4)) - T);
   d = min(d, mask_deck_logo_seg(q, vec2(1.9, 3.4), vec2(0.0, -3.4)) - T);
   // E
   q = p.xy - vec2(12.4, 0.0);
   d = min(d, mask_deck_logo_seg(q, vec2(-1.55, 3.4), vec2(-1.55, -3.4)) - T);
   d = min(d, mask_deck_logo_seg(q, vec2(-1.55, 3.4), vec2(1.6, 3.4)) - T);
   d = min(d, mask_deck_logo_seg(q, vec2(-1.55, 0.0), vec2(1.05, 0.0)) - T);
   d = min(d, mask_deck_logo_seg(q, vec2(-1.55, -3.4), vec2(1.6, -3.4)) - T);
   return clamp(smoothstep(0.08, -0.08, d) * back, 0.0, 1.0);
}
