// @node mirror
// @name Mirror
// @category Symmetry
// @icon mirror
// @space parent
// @param mirror_x bool scalar 1 label="Mirror X"
// @param mirror_y bool scalar 0 label="Mirror Y"
// @param mirror_z bool scalar 0 label="Mirror Z"
vec3 warp(vec3 p)
{
   // Mirrors across the parent's axes (the world's for a top-level object), as 3ds Max's Symmetry does with its
   // mirror at the world origin: an object placed on one side gets a copy on the other, however it is turned
   return vec3(mirror_x != 0 ? abs(p.x) : p.x, mirror_y != 0 ? abs(p.y) : p.y, mirror_z != 0 ? abs(p.z) : p.z);
}
