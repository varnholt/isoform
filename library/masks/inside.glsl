// @node inside
// @name Inside
// @category Masks
// @order 58
float mask(SurfaceInfo info)
{
   // the inside of a hollow Growing Spiral, up to the middle of its lip: the pearl lining of a shell, the bore of a horn
   const float inside_part = 1.0;  // as in the modifier's coordinates()
   return (abs(info.coordinates.part - inside_part) < 0.5) ? 1.0 : 0.0;
}
