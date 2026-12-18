// @node gear_outline
// @name Gear Outline
// @category 2D
// @create radius(radius)
// @param teeth float count 12 min=3 max=200 label="Teeth"
// @param radius float length 20 min=0 label="Outer radius"
// @param depth float length 3 min=0 label="Tooth depth"
float sdf2d(vec2 p)
{
   // Root disk plus one rounded tooth (a stadium along the x axis) in a mirrored sector.
   // The fold and the union are 1-Lipschitz, so the result is exact outside and a bound inside.
   float n = max(floor(teeth + 0.5), 3.0);
   float sector = 6.28318530718 / n;
   float a = mod(atan(p.y, p.x) + 0.5 * sector, sector) - 0.5 * sector;
   vec2 q = length(p) * vec2(cos(abs(a)), sin(abs(a)));
   float root = max(radius - min(depth, 0.8 * radius), 0.0);
   // tooth half width: a quarter of the root chord per tooth keeps the tooth in its sector
   float tw = 0.5 * root * sin(0.5 * sector);
   float x0 = root - tw;
   float x1 = max(radius - tw, x0);
   vec2 s = vec2(q.x - clamp(q.x, x0, x1), q.y);
   return min(length(p) - root, length(s) - tw);
}
