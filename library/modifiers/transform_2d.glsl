// @node transform_2d
// @name Transform 2D
// @category 2D
// @icon move
// @param shift vec2 length 0 0 label="Move"
// @param rotation float angle 0 min=-360 max=360 label="Rotate"
vec2 warp2d(vec2 p)
{
   // inverse transform of the sample point: undo the move, then rotate back
   vec2 q = p - shift;
   float c = cos(rotation);
   float s = sin(rotation);
   return vec2(c * q.x + s * q.y, -s * q.x + c * q.y);
}
