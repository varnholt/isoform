// @node enclosure
// @name Enclosure
// @category Print helpers
// @create base(outer_size.x, outer_size.y) height(outer_size.z)
// @param outer_size vec3 length 60 40 30 min=1 label="Outer size"
// @param wall float length 2 min=0.4 label="Wall thickness"
// @param corner_radius float length 3 min=0 label="Corner radius"
// @param lip_height float length 3 min=0 label="Lid lip height"

float sdf(vec3 p)
{
   // stands on z = 0, open at the top; the top lip_height of the inner wall is cut back
   // by half the wall so a lid plate drops in and rests on the step
   vec2 halfSize = 0.5 * outer_size.xy;
   float height = outer_size.z;
   float w = min(wall, 0.25 * min(halfSize.x, halfSize.y));
   float radius = min(corner_radius, min(halfSize.x, halfSize.y));
   float lip = clamp(lip_height, 0.0, height - w);

   float outer = extrudeRound(sdRoundBox2(p.xy, halfSize, radius), p.z, 0.0, height, 0.0);
   // the cavities reach past the top so the box stays open
   float cavity = extrudeRound(sdRoundBox2(p.xy, halfSize - w, max(radius - w, 0.0)), p.z, w, height + w, 0.0);
   float rebate = extrudeRound(sdRoundBox2(p.xy, halfSize - 0.5 * w, max(radius - 0.5 * w, 0.0)), p.z,
                               height - lip, height + w, 0.0);
   // subtraction of exact distances: a lower bound
   return max(outer, -min(cavity, rebate));
}
