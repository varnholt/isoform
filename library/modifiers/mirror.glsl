// @node mirror
// @name Mirror
// @category Symmetry
// @param mirror_x bool scalar 1 label="Mirror X"
// @param mirror_y bool scalar 0 label="Mirror Y"
// @param mirror_z bool scalar 0 label="Mirror Z"
vec3 warp(vec3 p)
{
   // copies the positive side onto the negative side
   return vec3(mirror_x != 0 ? abs(p.x) : p.x, mirror_y != 0 ? abs(p.y) : p.y, mirror_z != 0 ? abs(p.z) : p.z);
}
