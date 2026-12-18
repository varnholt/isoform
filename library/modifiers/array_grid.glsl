// @node array_grid
// @name Linear Array
// @category Repeat
// @icon grid_array
// @param count vec3 count 3 1 1 min=1 label="Copies X / Y / Z"
// @param spacing vec3 length 25 25 25 min=0.001
vec3 warp(vec3 p)
{
   vec3 n = max(floor(count + 0.5), 1.0);
   vec3 first = 0.5 * (n - 1.0);
   vec3 index = clamp(floor(p / spacing + first + 0.5), vec3(0.0), n - 1.0);
   return p - spacing * (index - first);
}
