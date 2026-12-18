// @node radial_symmetry
// @name Radial Symmetry
// @category Repeat
// @icon radial
// @param folds float count 6 min=1 max=64 label="Copies"
// @param rotation float angle 0 label="Rotation"
vec3 warp(vec3 p)
{
   // kaleidoscope around Z: every sector is folded onto [0, sector/2] and mirrored,
   // so the input shape only needs to be modelled in the first half sector
   float sector = 6.28318530718 / max(floor(folds + 0.5), 1.0);
   float a = atan(p.y, p.x) - rotation;
   a = abs(mod(a + 0.5 * sector, sector) - 0.5 * sector);
   float r = length(p.xy);
   return vec3(r * cos(a), r * sin(a), p.z);
}
