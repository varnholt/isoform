// @node watch_hand
// @name Watch Hand
// @category Mechanical
// @retired
// @order 1066
// @create radius(hand_length)
// @param hand_length float length 130 min=1 label="Length"
// @param tail float length 28 min=0 label="Tail"
// @param width float length 15 min=0.1 label="Width"
// @param height float length 4 min=0.05 label="Height"
// @param hub float length 9 min=0 label="Hub radius"
// A faceted watch hand (dauphine): widest near the axis, pointed at both ends, with a ridge along the middle that splits
// the light. Points towards +Y and turns about Z.
float sdf(vec3 p)
{
   float x = abs(p.x);
   float widest = 0.16 * hand_length;
   float reach = (p.y > widest) ? (hand_length - widest) : (widest + tail);
   vec2 n = normalize(vec2(reach, 0.5 * width));
   float outline = dot(vec2(x, abs(p.y - widest)) - vec2(0.5 * width, 0.0), n);
   // two sloping faces that meet in the ridge
   float slope = height / (0.5 * width);
   float roof = (p.z - 0.25 * height + slope * x * 0.75 - 0.75 * height) / sqrt(1.0 + 0.5625 * slope * slope);
   float d = max(max(outline, roof), -p.z);
   float r = length(p.xy);
   vec2 w = vec2(r - hub, abs(p.z - 0.6 * height) - 0.6 * height);
   float disc = max(max(w.x, w.y), 0.7071 * (w.x + w.y + 0.12 * hub));
   return min(d, disc);
}
