// @node hinge
// @name Hinge
// @category Structure
// @tags butt hinge, door, lid, pivot, leaf, knuckle, print in place
// @order 2750
// @param height float length 50 min=8 max=600 label="Height"
// @param leaf float length 24 min=4 max=300 label="Leaf width"
// @param thickness float length 2 min=0.3 max=20 label="Thickness"
// @param angle float angle 120 min=0 max=180 label="Opening"
// @param knuckles float count 1 choices=3|5|7 label="Knuckles"
// @param holes float count 3 min=1 max=10 label="Holes per leaf"
// @param size float count 3 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Screw"
// @param clearance float length 0.15 min=0.05 max=1 step=0.05 label="Clearance"
// @param piece float count 0 choices=Both|Fixed|Moving label="Show"
float sdf(vec3 p)
{
   // the fixed leaf lies on z = 0 along +x, the pin runs along y above the origin; 0 degrees is closed, 180 flat
   float t = min(thickness, 0.12 * leaf);
   float gap = min(clearance, 0.25 * t);
   float bore = 0.8 * t + gap;
   float barrel = bore + t;
   float start = barrel + gap;
   float count = 3.0 + 2.0 * floor(knuckles + 0.5);
   float pitch = height / count;
   float across = floor(holes + 0.5);
   float hole_pitch = height / across;
   float room = 0.5 * min(hole_pitch, leaf - start);
   float hole = min(metricHoleRadius(size, 1.0), 0.45 * room);
   float head = min(min(metricDiameter(size), 0.75 * room), hole + 0.8 * t);
   float middle = 0.5 * (start + leaf);
   float a = angle;
   float row = clamp(floor(p.y / pitch + 0.5 * count), 0.0, count - 1.0);
   float d = 1e5;
   for (int side = 0; side < 2; ++side)
   {
      if ((side == 0 && piece > 1.5) || (side == 1 && piece > 0.5 && piece < 1.5)) continue;
      float first = float(side);
      vec3 q = p;
      if (side == 1)
      {
         float h = p.z - barrel;
         q = vec3(p.x * cos(a) + h * sin(a), p.y, p.x * sin(a) - h * cos(a) + barrel);
      }
      // the nearest of this leaf's knuckles, which are every second one
      float own = row;
      if (mod(row + first, 2.0) > 0.5) own += q.y > pitch * (row - 0.5 * (count - 1.0)) ? 1.0 : -1.0;
      own = clamp(own, first, count - 1.0 - first);
      float y = abs(q.y - pitch * (own - 0.5 * (count - 1.0))) - 0.5 * (pitch - gap);
      float r = length(vec2(q.x, q.z - barrel));
      float level = abs(q.z - 0.5 * t) - 0.5 * t;
      float tube = metricIntersect(max(r - barrel, bore - r), y);
      float tab = metricIntersect(metricIntersect(max(-q.x, q.x - start - t), y), level);
      float plan = machineRectangle(vec2(q.x - middle, q.y), 0.5 * vec2(leaf - start, height), q.x > middle ? 0.5 * room : 0.0);
      float c = length(vec2(q.x - middle, machineRow(q.y, across, hole_pitch)));
      float plate = max(metricIntersect(plan, level), max(hole - c, 0.7071068 * (head - c - max(t - q.z, 0.0))));
      d = min(d, min(plate, min(tube, tab)));
   }
   if (piece < 1.5)
   {
      float r = length(vec2(p.x, p.z - barrel)) - 0.8 * t;
      float y = abs(p.y) - 0.5 * height - 0.4 * t;
      d = min(d, max(metricIntersect(r, y), 0.7071068 * (r + y + 0.2 * t)));
   }
   return d;
}
