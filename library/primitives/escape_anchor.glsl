// @node escape_anchor
// @name Escape Anchor
// @category Turning
// @tags clock, watch, escapement, lever, pallet fork, pendulum, tick
// @order 2461
// @param teeth float count 15 min=8 max=60 label="Wheel teeth"
// @param wheel_radius float length 20 min=0.5 label="Wheel radius"
// @param span float count 3 min=2 max=9 label="Teeth between the pallets"
// @param thickness float length 2 min=0.05 label="Thickness"
// @param lever float length 12 min=0 label="Lever length"
// @param bore_diameter float length 1.5 min=0 label="Bore diameter"
// @param clockwise float count 0 choices="Counterclockwise|Clockwise" label="Wheel runs"
// The part that lets an escape wheel through one half tooth at a time. Pick Turned by: the escape wheel, and it moves to
// the right distance, takes the wheel's teeth and radius, and rocks while the wheel ticks. The wheel lies towards -Y. The
// lever points up and can push a balance wheel; for a pendulum clock hang a rod on its axle instead.
// src/core/escapement.cpp has the same proportions.

// a pallet: a band round the pivot that ends in a slanted face; side 1 is right of the pivot, back is towards the arm
float escape_anchor_pallet(vec2 p, float side, float middle, float reach, float pitch)
{
   float halfWidth = 0.15 * pitch;
   float r = length(p);
   float along = side * (side * middle - 1.5707963 - atan(p.y, p.x));
   along = mod(along + 3.14159265, 6.28318530718) - 3.14159265;
   // the tooth meets the outer corner of the first pallet and the inner corner of the second one; the face is slanted, so
   // the tooth pushes the anchor on while it slides off
   float across = clamp((r - reach) / (2.0 * halfWidth), -0.5, 0.5);
   float face = (-0.036 + 0.12 * (0.5 - side * across)) * pitch / reach;
   float end = r * (along - face) / 1.12;
   float back = r * (-0.5 * pitch / reach - along);
   return max(abs(r - reach) - halfWidth, max(end, back));
}

float sdf(vec3 p)
{
   float n = max(floor(teeth + 0.5), 3.0);
   float pitch = 6.28318530718 / n;
   float beta = 0.5 * (floor(span + 0.5) - 0.5) * pitch;  // half the angle between the pallets, seen from the wheel
   float reach = tan(beta);  // from the pivot to where the teeth pass, in wheel radii
   float middle = 1.5707963 - beta;
   vec2 q = p.xy / wheel_radius;
   q.x = (clockwise > 0.5) ? -q.x : q.x;

   float d = 1e9;
   for (int i = 0; i < 2; i++)
   {
      float side = (i == 0) ? 1.0 : -1.0;
      d = min(d, escape_anchor_pallet(q, side, middle, reach, pitch));
      float turn = side * middle - 1.5707963 + side * 0.38 * pitch / reach;
      vec2 arm = reach * vec2(cos(turn), sin(turn));
      d = min(d, length(q - arm * clamp(dot(q, arm) / dot(arm, arm), 0.0, 1.0)) - 0.1 * pitch);
   }
   d *= wheel_radius;
   // the hub stays clear of the teeth that pass below it
   float room = 0.8 * (1.0 / cos(beta) - 1.0) * wheel_radius;
   float hub = min(max(0.2 * pitch * wheel_radius, 0.5 * bore_diameter + 0.06 * wheel_radius), room);
   float bore = min(0.5 * bore_diameter, 0.7 * hub);
   d = min(d, length(p.xy) - hub);
   if (lever > 0.0)
   {
      // a tapered bar with a small fork at its end
      float t = clamp(p.y / lever, 0.0, 1.0);
      float halfBar = 0.05 * wheel_radius;
      float bar = max(abs(p.x) - mix(1.4, 0.8, t) * halfBar, max(-p.y, p.y - lever)) / 1.02;
      vec2 end = p.xy - vec2(0.0, lever);
      vec2 box = abs(end) - vec2(1.9, 1.3) * halfBar;
      float fork = length(max(box, 0.0)) + min(max(box.x, box.y), 0.0);
      fork = max(fork, -max(abs(end.x) - 0.8 * halfBar, -end.y));
      d = min(d, min(bar, fork));
   }
   d = max(d, bore - length(p.xy));
   vec2 w = vec2(d, abs(p.z - 0.5 * thickness) - 0.5 * thickness);
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
