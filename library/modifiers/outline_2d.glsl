// @node outline_2d
// @name Outline 2D
// @category 2D
// @icon outline
// @param thickness float length 1 min=0 label="Wall thickness"
float adjust2d(float d, vec2 p)
{
   // onion: a wall of the given thickness centred on the outline
   return abs(d) - 0.5 * thickness;
}
