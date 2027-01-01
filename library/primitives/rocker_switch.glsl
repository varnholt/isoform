// @node rocker_switch
// @name Rocker Switch
// @category Controls
// @tags on off, power, mains, paddle, toggle, panel, snap in
// @order 2640
// @param width float length 13 min=3 max=100 label="Panel hole width"
// @param depth float length 19 min=3 max=150 label="Panel hole length"
// @param tilt float angle 12 min=-15 max=15 label="Rocker"
// @param piece float count 0 choices=Whole|Housing|Rocker label="Show"
// @param bezel_width float length 0 min=0 max=300 zero=standard label="Bezel width"
// @param bezel_height float length 0 min=0 max=300 zero=standard label="Bezel height"
// @param body_depth float length 0 min=0 max=300 zero=standard label="Body depth"
float sdf(vec3 p)
{
   // the panel's front is z = 0: the bezel lies on it, the housing is behind. The rocker tips along the y axis. Show the
   // housing and the rocker as two objects to give them different colours
   vec2 hole = 0.5 * vec2(width, depth);
   float least = min(hole.x, hole.y);
   float border = metricOwn(bezel_width, 0.16 * least, 0.08 * least, least);
   float rim = metricOwn(bezel_height, 0.22 * least, 0.1 * least, least);
   float edge = 0.05 * least;
   vec2 open = hole - 0.14 * least;
   float turn = 0.94 * open.y;
   float pivot = rim - 0.08 * turn;
   float ground = pivot - 0.66 * turn;
   float back = -metricOwn(body_depth, 0.25 * turn - ground, max(0.05 * least - ground, 0.1 * least), 300.0);
   float d = 1e6;
   if (piece < 1.5)
   {
      vec2 q = vec2(machineRectangle(p.xy, hole, 0.15 * least), p.z);
      float far = 4.0 * max(hole.x, hole.y);
      vec4 s = machineFrom(q, vec2(-far, back));
      s = machineTo(s, q, vec2(-edge, back));
      s = machineTo(s, q, vec2(0.0, back + edge));
      s = machineTo(s, q, vec2(0.0, 0.0));
      s = machineTo(s, q, vec2(border, 0.0));
      s = machineTo(s, q, vec2(border, rim - edge));
      s = machineTo(s, q, vec2(border - edge, rim));
      s = machineTo(s, q, vec2(-far, rim));
      s = machineTo(s, q, vec2(-far, back));
      float well = max(machineRectangle(p.xy, open, 0.1 * least), ground - p.z);
      d = max(machineDistance(s), -well);
      vec3 tag = vec3(p.x, machineRow(p.y, 3.0, 0.6 * hole.y), p.z - back + 0.35 * least);
      d = min(d, machineBox(tag, vec3(0.32, 0.06, 0.4) * least));
   }
   if (piece < 0.5 || piece > 1.5)
   {
      vec3 l = vec3(p.x, p.y * cos(tilt) - (p.z - pivot) * sin(tilt), (p.z - pivot) * cos(tilt) + p.y * sin(tilt));
      float wide = open.x - 0.04 * least;
      float bevel = 0.06 * least;
      float level = 0.9702957 * l.z - 0.2419219 * abs(l.y) - 0.1 * turn;  // above the V on top
      float section = max(length(vec2(l.y, l.z)) - turn, max(level, -l.z - 0.4 * turn));
      float side = abs(l.x) - wide;
      d = min(d, max(max(section, side), 0.7071068 * (section + side + bevel)));
      // a line and a ring mark on and off
      float mark = min(turn, 1.5 * wide);
      vec3 m = vec3(l.x, 0.9702957 * abs(l.y) + 0.2419219 * l.z - 0.55 * turn, level);
      float sign_shape = abs(length(vec2(m.x, m.y)) - 0.125 * mark) - 0.025 * mark;
      if (l.y > 0.0) sign_shape = machineRectangle(vec2(m.x, m.y), vec2(0.03, 0.15) * mark, 0.0);
      d = min(d, metricIntersect(sign_shape, abs(m.z) - 0.04 * mark));
   }
   return d;
}
