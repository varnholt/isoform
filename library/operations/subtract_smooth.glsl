// @node subtract_smooth
// @name Subtract, smooth
// @mode subtract
// @blend smooth
// @param radius float length 2 min=0 label="Fillet radius"
float combine(float a, float b)
{
   float k = max(radius, 1e-5);
   float h = max(k - abs(a + b), 0.0) / k;
   return max(a, -b) + h * h * k * 0.25;
}
