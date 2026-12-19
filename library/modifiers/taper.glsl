// @node taper
// @name Taper
// @category Deform
// @icon taper
// @param amount float scalar 0.5 min=-0.99 max=0.99 label="Top scale change"
// @param height float length 20 min=0.001 label="Over height"
// @param curve float scalar 1 min=1 max=4 label="Curve (1 = straight)"
// @param ease bool scalar 0 label="Ease in and out"
// The cross-section scales by s = 1 - amount * f(t)^curve, t running from 0 at the bottom to 1 at the top of the
// height, f(t) = t, or smoothstep(t) when eased. A curve above 1 keeps the width longer and narrows late; the ease
// rounds both ends, so a stretched ellipsoid becomes a rounded teardrop.

float taperScale(float z, float amount, float height, float curve, int ease)
{
   float t = clamp(z / height + 0.5, 0.0, 1.0);
   float f = (ease != 0) ? t * t * (3.0 - 2.0 * t) : t;
   return 1.0 - amount * pow(f, curve);
}
vec3 warp(vec3 p)
{
   return vec3(p.xy / taperScale(p.z, amount, height, curve, int(ease)), p.z);
}
float adjust(float d, vec3 p)
{
   // Bound the change of q = p.xy / s over a trial step. For displacement v,
   // delta q = (v.xy - q * delta s) / (s + delta s). Using the actual scale at
   // the other end avoids dividing by the smallest scale twice near the tip.
   float s = taperScale(p.z, amount, height, curve, int(ease));
   float reach = abs(d) * min(s, 1.0);
   float lo = clamp((p.z - reach) / height + 0.5, 0.0, 1.0);
   float hi = clamp((p.z + reach) / height + 0.5, 0.0, 1.0);
   // Bound the derivative over the whole interval, including the peak of smoothstep.
   float peak = clamp(0.5, lo, hi);
   float slope = (int(ease) != 0) ? 6.0 * peak * (1.0 - peak) : 1.0;
   float f = (int(ease) != 0) ? hi * hi * (3.0 - 2.0 * hi) : hi;
   float rate = (lo == hi) ? 0.0 : abs(amount) * curve * pow(max(f, 1e-6), curve - 1.0) * slope / height;
   float shear = length(p.xy) * rate / s;
   // For a step r, the warped displacement is bounded by r * bound / (s - r * rate).
   // Solve for the step that cannot exceed the available distance in warped space.
   float bound = sqrt(1.0 + shear * shear + s * s);
   float step_size = abs(d) * s / (bound + abs(d) * rate);
   return sign(d) * min(step_size, reach);
}
