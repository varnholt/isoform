// @node revolve
// @name Revolve
// @category 2D to 3D
// @icon revolve
// @param axis_offset float length 0 min=0 label="Distance from axis"
// @param sweep float angle 360 min=1 max=360 label="Sweep angle"
float lift(vec3 p)
{
   // profile X = distance from the Z axis, profile Y = Z
   float full = profile(vec2(length(p.xy) - axis_offset, p.z));
   if (sweep >= 6.2831)
   {
      return full;
   }
   // the sweep is symmetric around +X, so fold onto the upper half
   vec2 xy = vec2(p.x, abs(p.y));
   float half_sweep = 0.5 * sweep;
   vec2 u = vec2(cos(half_sweep), sin(half_sweep));
   float across = u.x * xy.y - u.y * xy.x;
   float along = dot(xy, u);
   if (atan(xy.y, xy.x) <= half_sweep)
   {
      // inside the sweep: cut the full revolve at the end plane (a bound)
      float to_end = (along > 0.0) ? abs(across) : length(xy);
      return max(full, -to_end);
   }
   // Outside the sweep the nearest point lies on the end face: turning a solid point towards
   // p only brings it closer. Distance = off-plane part combined with the in-plane profile.
   float radial = max(along, 0.0);
   float off_plane = length(xy - u * radial);
   float in_plane = max(profile(vec2(radial - axis_offset, p.z)), 0.0);
   return sqrt(off_plane * off_plane + in_plane * in_plane);
}
