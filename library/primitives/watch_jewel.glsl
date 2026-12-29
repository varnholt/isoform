// @node watch_jewel
// @name Watch Jewel
// @category Mechanical
// @order 1064
// @create radius(radius)
// @param radius float length 7 min=0.2 label="Jewel radius"
// @param setting float length 2.2 min=0 label="Setting width"
// @param height float length 3 min=0.1 label="Height"
// @param pivot float length 1 min=0 label="Pivot radius"
// A ruby bearing pressed into a gold setting, with an oil cup and the steel pivot that turns in it. The Part mask gives
// each part its own material: 1 ruby, 2 setting, 3 pivot. Stands on z = 0.
float sdf(vec3 p)
{
   float r = length(p.xy);
   // ruby: a domed disc with a round cup
   float ruby = max(length(p - vec3(0.0, 0.0, 0.82 * height - 3.0 * radius)) - 3.0 * radius, max(r - radius, -p.z));
   float cup = 0.52 * radius;
   ruby = max(ruby, cup - length(p - vec3(0.0, 0.0, 0.82 * height + 0.45 * cup)));
   // setting: a ring with a bevel towards the jewel and a rounded shoulder
   vec2 w = vec2(abs(r - radius - 0.5 * setting) - 0.5 * setting, abs(p.z - 0.5 * height) - 0.5 * height);
   float ring = min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
   ring = max(ring, 0.70710678 * (w.x + w.y + 0.35 * setting));
   float tip = length(vec3(p.xy, max(p.z - 0.62 * height, 0.0))) - pivot;
   tip = max(tip, -p.z);
   float d = min(ruby, min(ring, tip));
   surface_part = (d == ruby) ? 1.0 : ((d == ring) ? 2.0 : 3.0);
   return d;
}
