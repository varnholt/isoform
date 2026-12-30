// @node watch_dial
// @name Watch Dial
// @category Mechanical
// @retired
// @order 1065
// @create radius(radius)
// @param radius float length 172 min=5 label="Radius"
// @param thickness float length 5 min=0.1 label="Thickness"
// @param marker_length float length 32 min=0 label="Marker length"
// @param marker_width float length 7 min=0 label="Marker width"
// @param marker_height float length 5 min=0 label="Marker height"
// @param seconds float length 44 min=0 label="Seconds dial radius"
// @param seconds_offset float length 78 min=0 label="Seconds dial offset"
// A watch dial with bevelled hour markers, a doubled one at 12, a minute track and a sunken seconds dial at 6 (radius 0
// for none). 12 lies towards +Y, the top face is at z = thickness. The Part mask gives each part its own material:
// 1 dial, 2 markers, 3 printed tracks, 4 seconds dial.
float watchDialBox(vec3 p, vec3 b, float bevel)
{
   vec3 q = abs(p) - b;
   float d = length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0);
   return max(d, 0.57735 * (max(q.x, q.y) + max(q.z, min(q.x, q.y)) + q.z + bevel));
}

float sdf(vec3 p)
{
   float r = length(p.xy);
   float top = p.z - thickness;
   vec2 w = vec2(r - radius, abs(p.z - 0.5 * thickness) - 0.5 * thickness);
   float d = min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
   surface_part = 1.0;

   // seconds dial: a shallow round step with its own track
   vec2 s = p.xy + vec2(0.0, seconds_offset);
   float sr = length(s);
   if (seconds > 0.0)
   {
      float sink = max(sr - seconds, -(top + 0.45 * thickness));
      sink = max(sink, 0.7071 * (sr - seconds - top));
      if (-sink > d - 0.02)
      {
         surface_part = 4.0;
      }
      d = max(d, -sink);
   }

   // printed tracks: thin ink, a hair above the dial
   float turn = atan(p.x, p.y);
   float minute = 0.10471975512;
   float m = floor(turn / minute + 0.5);
   float a = turn - m * minute;
   bool five = mod(abs(m), 5.0) < 0.5;
   float dash = max(abs(r * sin(a)) - (five ? 0.0075 : 0.0035) * radius, abs(r - 0.945 * radius) - (five ? 0.026 : 0.02) * radius);
   if (seconds > 0.0)
   {
      float turn2 = atan(s.x, s.y);
      float m2 = floor(turn2 / minute + 0.5);
      float a2 = turn2 - m2 * minute;
      bool ten = mod(abs(m2), 10.0) < 0.5;
      float dash2 = max(abs(sr * sin(a2)) - (ten ? 0.0045 : 0.0025) * radius, abs(sr - 0.87 * seconds) - (ten ? 0.07 : 0.04) * seconds);
      dash2 = max(dash2, abs(top + 0.45 * thickness) - 0.0012 * radius);
      dash = min(max(dash, abs(top) - 0.0012 * radius), dash2);
   }
   else
   {
      dash = max(dash, abs(top) - 0.0012 * radius);
   }
   if (dash < d)
   {
      d = dash;
      surface_part = 3.0;
   }

   // markers: long bars with bevelled tops
   float hour = 0.52359877560;
   float h = floor(turn / hour + 0.5);
   float b = turn - h * hour;
   vec3 q = vec3(r * sin(b), r * cos(b) - (0.89 * radius - 0.5 * marker_length), top - 0.5 * marker_height);
   bool twelve = abs(h) < 0.5;
   bool six = (abs(h) > 5.5) && (seconds > 0.0);
   q.x = twelve ? (abs(q.x) - 0.75 * marker_width) : q.x;
   float shorter = six ? (0.5 * marker_length - 0.0 - max(0.5 * (0.89 * radius - seconds_offset - seconds) - 3.0, 1.0)) : 0.0;
   q.y -= shorter;
   float bar = watchDialBox(q, vec3(0.5 * marker_width, 0.5 * marker_length - shorter, 0.5 * marker_height), 0.45 * marker_height);
   if (bar < d)
   {
      d = bar;
      surface_part = 2.0;
   }
   return 0.9 * d;
}
