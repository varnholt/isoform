// @node clock_hand
// @name Clock Hand
// @category 2D
// @create radius(hand_length)
// @param style float count 2 choices=Baton|Dauphine|Sword|Leaf|Arrow|Breguet|Ball label="Style"
// @param hand_length float length 40 min=0.1 label="Length"
// @param tail float length 8 min=0 label="Tail"
// @param width float length 5 min=0.05 label="Width"
// @param hub float length 3 min=0 label="Hub radius"
// @param hole float length 1 min=0 label="Hole radius"
// A hand for a clock, watch, gauge or compass. It points up (+Y) and turns about the origin: extrude it, with a bevel for
// facets, then set it on an axle or let the time of day turn it. Baton is a plain bar, Dauphine a long kite, Sword widens
// towards the tip, Leaf is curved, Arrow and Breguet (an open ring) sit on a thin bar, Ball ends in a disc.

// a shape the same left and right: half widths x at rising heights y
float clock_hand_outline(vec2 p, vec2 s0, vec2 s1, vec2 s2, vec2 s3)
{
   vec2 stations[4] = vec2[4](s0, s1, s2, s3);
   p.x = abs(p.x);
   vec2 low = p - vec2(min(p.x, s0.x), s0.y);
   vec2 high = p - vec2(min(p.x, s3.x), s3.y);
   float d = min(dot(low, low), dot(high, high));
   bool inside = false;
   for (int i = 0; i < 3; i++)
   {
      vec2 side = stations[i + 1] - stations[i];
      vec2 q = p - stations[i];
      vec2 away = q - side * clamp(dot(q, side) / max(dot(side, side), 1e-12), 0.0, 1.0);
      d = min(d, dot(away, away));
      inside = inside || ((q.y >= 0.0) && (q.y < side.y) && (q.x * side.y < side.x * q.y));
   }
   return (inside ? -1.0 : 1.0) * sqrt(d);
}

// a pointed oval from y = 0 up, bounded by two arcs
float clock_hand_leaf(vec2 p, float size, float halfWidth)
{
   float halfLength = 0.5 * size;
   halfWidth = min(halfWidth, halfLength);
   p = vec2(abs(p.x), abs(p.y - halfLength));
   float arc = (halfLength * halfLength + halfWidth * halfWidth) / (2.0 * halfWidth);
   float centre = arc - halfWidth;
   return ((p.y - halfLength) * centre > p.x * halfLength) ? length(p - vec2(0.0, halfLength)) : (length(p + vec2(centre, 0.0)) - arc);
}

float sdf2d(vec2 p)
{
   float reach = hand_length;
   float w = 0.5 * width;
   float thin = 0.3 * w;
   float d;
   if (style < 0.5)
   {
      d = clock_hand_outline(p, vec2(w, -tail), vec2(w, 0.0), vec2(w, 0.5 * reach), vec2(w, reach));
   }
   else if (style < 1.5)
   {
      d = clock_hand_outline(p, vec2(0.0, -tail), vec2(w, 0.16 * reach), vec2(0.5 * w, 0.58 * reach), vec2(0.0, reach));
   }
   else if (style < 2.5)
   {
      d = clock_hand_outline(p, vec2(thin, -tail), vec2(thin, 0.0), vec2(w, max(reach - 3.0 * w, 0.6 * reach)), vec2(0.0, reach));
   }
   else if (style < 3.5)
   {
      d = clock_hand_leaf(p, reach, w);
      d = min(d, clock_hand_outline(p, vec2(thin, -tail), vec2(thin, -0.5 * tail), vec2(thin, 0.0), vec2(0.5 * thin, 0.3 * reach)));
   }
   else if (style < 4.5)
   {
      float head = max(reach - 2.5 * w, 0.5 * reach);
      d = clock_hand_outline(p, vec2(thin, -tail), vec2(thin, 0.0), vec2(thin, 0.5 * head), vec2(thin, head));
      d = min(d, clock_hand_outline(p, vec2(w, head), vec2(0.75 * w, mix(head, reach, 0.25)), vec2(0.5 * w, mix(head, reach, 0.5)), vec2(0.0, reach)));
   }
   else if (style < 5.5)
   {
      // the opening is moved outwards, so the ring is thicker towards the hub
      float eye = 0.74 * reach;
      float out0 = eye + 0.8 * w;
      d = clock_hand_outline(p, vec2(1.2 * thin, -tail), vec2(1.2 * thin, 0.0), vec2(1.1 * thin, 0.5 * eye), vec2(thin, max(eye - 0.8 * w, 0.5 * eye)));
      d = min(d, clock_hand_outline(p, vec2(thin, out0), vec2(0.8 * thin, mix(out0, reach, 0.3)), vec2(0.5 * thin, mix(out0, reach, 0.6)), vec2(0.0, reach)));
      d = min(d, max(length(p - vec2(0.0, eye)) - w, 0.68 * w - length(p - vec2(0.0, eye + 0.12 * w))));
   }
   else
   {
      d = clock_hand_outline(p, vec2(thin, -tail), vec2(thin, 0.0), vec2(thin, 0.5 * (reach - w)), vec2(thin, max(reach - w, 0.0)));
      d = min(d, length(p - vec2(0.0, reach - w)) - w);
   }
   float r = length(p);
   return max(min(d, r - hub), hole - r);
}
