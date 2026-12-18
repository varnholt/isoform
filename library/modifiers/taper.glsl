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

// returns the scale s at height z and how fast f(t)^curve changes there (per unit of t)
vec2 taperScaleAndRate(float z, float amount, float height, float curve, int ease)
{
   float t = clamp(z / height + 0.5, 0.0, 1.0);
   float f = (ease != 0) ? t * t * (3.0 - 2.0 * t) : t;
   float slope = (ease != 0) ? 6.0 * t * (1.0 - t) : 1.0;
   float rate = step(abs(z / height), 0.5) * curve * pow(max(f, 1e-6), curve - 1.0) * slope;
   return vec2(1.0 - amount * pow(f, curve), rate);
}
vec3 warp(vec3 p)
{
   return vec3(p.xy / taperScaleAndRate(p.z, amount, height, curve, int(ease)).x, p.z);
}
float adjust(float d, vec3 p)
{
   // Taper scales the cross-section by 1/s and, since s changes with height, also shears it away from the axis:
   // space stretches by up to sqrt(1/s^2 + shear^2 + 1), and the distance shrinks by that much. The way to the
   // surface may pass where s is smaller or changes faster, so s and its rate are also read a little above and
   // below, as far as the surface is surely away (capped, so far away rays still take long steps).
   float reach = min(abs(d) * min(1.0 - max(amount, 0.0), 1.0), 0.25 * height);
   vec2 here = taperScaleAndRate(p.z, amount, height, curve, int(ease));
   vec2 below = taperScaleAndRate(p.z - reach, amount, height, curve, int(ease));
   vec2 above = taperScaleAndRate(p.z + reach, amount, height, curve, int(ease));
   float s = min(here.x, min(below.x, above.x));
   float rate = max(here.y, max(below.y, above.y));
   float shear = (length(p.xy) + reach) * abs(amount) * rate / (height * s * s);
   return d / sqrt(1.0 / (s * s) + shear * shear + 1.0);
}
