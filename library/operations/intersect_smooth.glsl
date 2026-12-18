// @node intersect_smooth
// @name Intersect, smooth
// @mode intersect
// @blend smooth
// @param radius float length 2 min=0 label="Blend radius"
float combine(float a, float b)
{
   float k = max(radius, 1e-5);
   float h = max(k - abs(a - b), 0.0) / k;
   return max(a, b) + h * h * k * 0.25;
}
