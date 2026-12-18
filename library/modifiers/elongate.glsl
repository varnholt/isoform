// @node elongate
// @name Stretch
// @category Deform
// @icon stretch
// @param amount vec3 length 10 0 0 min=0 label="Stretch X / Y / Z"
vec3 warp(vec3 p)
{
   // pulls the shape apart at its centre, keeping the ends and roundings intact
   vec3 h = 0.5 * amount;
   return p - clamp(p, -h, h);
}
