// @node union_smooth
// @name Add, smooth
// @mode union
// @blend smooth
// @param radius float length 2 min=0 label="Blend radius"
float combine(float a, float b)
{
   // iq's quadratic smooth minimum; radius is the width of the blend zone
   float k = max(radius, 1e-5);
   float h = max(k - abs(a - b), 0.0) / k;
   return min(a, b) - h * h * k * 0.25;
}
float weight(float a, float b)
{
   return clamp(0.5 + 0.5 * (a - b) / max(radius, 1e-5), 0.0, 1.0);
}
