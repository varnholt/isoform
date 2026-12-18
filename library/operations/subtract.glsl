// @node subtract
// @name Subtract
// @mode subtract
// @blend sharp
float combine(float a, float b)
{
   return max(a, -b);
}
