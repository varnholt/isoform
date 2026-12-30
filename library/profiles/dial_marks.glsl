// @node dial_marks
// @name Dial Marks
// @category 2D
// @create radius(radius)
// @param radius float length 40 min=0.1 label="Radius (outer ends)"
// @param divisions float count 60 min=1 max=360 label="Divisions"
// @param mark_length float length 2 min=0 label="Length"
// @param mark_width float length 0.6 min=0 label="Width"
// @param long_every float count 5 min=0 max=360 label="Long mark every"
// @param long_length float length 4 min=0 label="Long length"
// @param long_width float length 1.4 min=0 label="Long width"
// @param ends float count 0 choices=Square|Round|Pointed label="Ends"
// @param start_angle float angle 0 label="First mark at"
// @param sweep_angle float angle 360 min=1 max=360 label="Sweep"
// The marks of a dial, gauge or scale: they go clockwise from the first mark, 0 degrees is up (+Y). A sweep below 360
// makes a scale with a mark at both ends. Long mark every 0 makes all marks the same. Round marks as long as they are
// wide are dots; pointed ones point at the centre. Extrude it thinly to print it on a dial, or higher for raised markers.

// one mark in its own frame: y runs outwards, 0 at the outer end; size is width and length
float dial_marks_mark(vec2 p, vec2 size, float ends)
{
   vec2 h = 0.5 * size;
   p = vec2(abs(p.x), p.y + h.y);
   if (ends > 1.5)
   {
      // a triangle, wide at the outer end
      vec2 tip = vec2(0.0, -h.y);
      vec2 side = vec2(h.x, 2.0 * h.y);
      vec2 toSide = p - tip - side * clamp(dot(p - tip, side) / max(dot(side, side), 1e-12), 0.0, 1.0);
      vec2 toTop = vec2(max(p.x - h.x, 0.0), p.y - h.y);
      bool inside = (side.x * (p.y - tip.y) > side.y * p.x) && (toTop.y < 0.0);
      return (inside ? -1.0 : 1.0) * sqrt(min(dot(toSide, toSide), dot(toTop, toTop)));
   }
   float rounding = (ends > 0.5) ? min(h.x, h.y) : 0.0;
   vec2 q = vec2(p.x, abs(p.y)) - h + rounding;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - rounding;
}

float sdf2d(vec2 p)
{
   float full = 6.28318530718;
   float n = max(floor(divisions + 0.5), 1.0);
   float every = floor(long_every + 0.5);
   bool closed = sweep_angle > full - 1e-3;
   float sector = min(sweep_angle, full) / n;
   float r = length(p);
   // clockwise from the first mark; the cut of an open scale lies in the middle of its gap
   float middle = closed ? 0.0 : (0.5 * sweep_angle);
   float a = mod(atan(p.x, p.y) - start_angle - middle + 0.5 * full, full) - 0.5 * full + middle;
   float nearest = floor(a / sector + 0.5);
   float step = max(every, 1.0);
   float longBefore = floor(a / sector / step) * step;
   float d = 1e9;
   for (int i = 0; i < 4; i++)
   {
      // the marks on both sides of the point, and the long ones, which may be nearer although they are further round
      float index = (i == 0) ? nearest : ((i == 1) ? (nearest + ((a > nearest * sector) ? 1.0 : -1.0)) : (longBefore + step * float(i - 2)));
      index = closed ? mod(index, n) : clamp(index, 0.0, n);
      bool isLong = (every > 0.5) && (mod(index + 0.5, step) < 1.0);
      float turn = a - index * sector;
      vec2 own = r * vec2(sin(turn), cos(turn)) - vec2(0.0, radius);
      d = min(d, dial_marks_mark(own, isLong ? vec2(long_width, long_length) : vec2(mark_width, mark_length), ends));
   }
   return d;
}
