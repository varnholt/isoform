// @node deck_controls
// @name Deck Controls
// @category Masks
// @order 130
// Raised control surfaces on the front and shoulder edge.
float mask_deck_controls_rb(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float mask_deck_controls_cross(vec2 p, float L, float W, float r)
{
   return min(mask_deck_controls_rb(p, vec2(L, W), r), mask_deck_controls_rb(p, vec2(W, L), r));
}

float mask(SurfaceInfo info)
{
   vec3 q = info.local;
   float ax = abs(q.x);

   // trackpads (raised plate at z = 0.8)
   float pad = mask_deck_controls_rb(vec2(ax - 105.85, q.y - 0.1), vec2(16.2, 16.2), 3.2);
   float padMask = smoothstep(0.08, -0.08, pad) * smoothstep(0.45, 0.6, q.z);

   // thumbsticks (collar, gap, cap)
   float sr = length(vec2(ax - 102.8, q.y - 34.5));
   float stickMask = smoothstep(15.0, 14.6, sr) * smoothstep(0.12, 0.4, q.z);

   // D-pad button in its pocket
   vec2 dp = q.xy - vec2(-131.7, 39.55);
   float dpad = mask_deck_controls_cross(dp, 11.05, 4.35, 0.9);
   float dpadMask = smoothstep(0.08, -0.08, dpad) * smoothstep(-3.4, -3.1, q.z);

   // A/B/X/Y buttons
   float btn = 1e9;
   btn = min(btn, length(q.xy - vec2(131.7, 30.85)) - 4.35);
   btn = min(btn, length(q.xy - vec2(140.45, 39.6)) - 4.35);
   btn = min(btn, length(q.xy - vec2(122.95, 39.6)) - 4.35);
   btn = min(btn, length(q.xy - vec2(131.7, 48.35)) - 4.35);
   float abxyMask = smoothstep(0.08, -0.08, btn) * smoothstep(-2.4, -2.1, q.z);

   // view / menu pills
   float vm = mask_deck_controls_rb(vec2(ax - 115.15, q.y - 51.9), vec2(4.3, 1.7), 1.7);
   float vmMask = smoothstep(0.08, -0.08, vm) * smoothstep(-2.4, -2.1, q.z);

   // steam / quick access pills
   float sq = mask_deck_controls_rb(vec2(ax - 97.65, q.y + 24.0), vec2(8.02, 3.2), 3.2);
   float sqMask = smoothstep(0.08, -0.08, sq) * smoothstep(-0.7, -0.4, q.z);

   float shoulder = 1e9;
   for (int i = 0; i < 2; i++)
   {
      float sx = (i == 0) ? -133.0 : 133.0;
      shoulder = min(shoulder, mask_deck_controls_rb(q.xz - vec2(sx, -2.6), vec2(6.7, 2.95), 1.65));
      shoulder = min(shoulder, mask_deck_controls_rb(q.xz - vec2(sx, -11.2), vec2(7.8, 3.5), 1.85));
   }
   float shoulderMask = smoothstep(0.08, -0.08, shoulder) * smoothstep(57.0, 57.4, q.y);

   float m = max(max(padMask, stickMask), max(dpadMask, max(abxyMask, max(vmMask, max(sqMask, shoulderMask)))));
   return clamp(m, 0.0, 1.0);
}
