// @node ripple
// @name Ripple
// @category Surface
// @icon ripple
// @param amplitude float length 0.5 min=0
// @param wavelength float length 8 min=0.001
float adjust(float d, vec3 p)
{
   vec3 w = sin(p * (6.28318530718 / wavelength));
   return d + amplitude * w.x * w.y * w.z;
}
