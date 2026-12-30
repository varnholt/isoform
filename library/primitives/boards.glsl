// @node boards
// @name Boards
// @category Props
// @tags planks, wood, wall, floor, door, crate, fence, pallet, lid, table, slats
// @order 3000
// @dress planks
// @param width float length 80 min=2 max=5000 label="Width"
// @param height float length 100 min=2 max=5000 label="Length"
// @param thickness float length 6 min=0.2 max=500 label="Thickness"
// @param boards float count 5 min=1 max=60 label="Boards"
// @param gap float length 0.8 min=0.02 max=500 label="Gap"
// @param edge float length 0.8 min=0.02 max=50 label="Bevel"
// @param uneven float length 1.5 min=0 max=100 label="Unevenness"
// @param seed float count 1 min=0 max=999 label="Variation"
float sdf(vec3 p)
{
   // upright boards side by side on z = 0, the back on y = 0 and the front towards -y
   float count = floor(boards + 0.5);
   float space = min(gap, 0.5 * width / count);
   float wide = (width - space * (count - 1.0)) / count;
   float pitch = wide + space;
   float bevel = min(edge, 0.25 * min(min(wide, thickness), height));
   float cut = min(uneven, 0.1 * height);
   float sunk = min(0.3 * uneven, 0.3 * thickness);
   float nearest = clamp(floor(p.x / pitch + 0.5 * count), 0.0, count - 1.0);
   float side = p.x > pitch * (nearest - 0.5 * (count - 1.0)) ? 1.0 : -1.0;
   float d = 1e6;
   for (int k = 0; k < 2; ++k)
   {
      float i = clamp(nearest + float(k) * side, 0.0, count - 1.0);
      float low = cut * machineVary(i, seed, 1.0);
      float high = height - cut * machineVary(i, seed, 2.0);
      float front = thickness - sunk * machineVary(i, seed, 3.0);
      vec3 q = abs(vec3(p.x - pitch * (i - 0.5 * (count - 1.0)), p.y + 0.5 * front, p.z - 0.5 * (low + high)));
      vec3 e = q - 0.5 * vec3(wide, front, high - low);
      float board = min(max(e.x, max(e.y, e.z)), 0.0) + length(max(e, 0.0));
      board = max(board, 0.7071068 * (e.y + max(e.x, e.z) + bevel));
      if (board < d)
      {
         d = board;
         surface_part = i + 1.0;
      }
   }
   return d;
}
