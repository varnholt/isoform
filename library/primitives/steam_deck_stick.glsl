// @node steam_deck_stick
// @name Deck Thumbstick
// @category Showcase
// @order 1004
// @hidden
// Thumbstick with concave cap (dish 11.50 mm centre to 12.16 mm rim), a narrow neck under
// the cap (4.73 mm stem), a trumpet-shaped flare up to the cap rim and a boot that is one
// surface with the collar.
// Local frame: origin at the stick centre on the front face, z out of the screen.
//
// Every surface is written as distance along the profile normal, (z - top(r)) / sqrt(1 + slope^2),
// with the slope bounded, so the field never exceeds the true distance and never shrinks to
// a near-zero plane: sphere tracing in the editor stays stable.

// Cap profile: dish out to r 6.5, an S-shaped bevel fitted to the measured rows out to
// r 7.4 (slope 0.203 at 6.5, -3.0 at 7.4), then a straight cone down to the rim edge
// (r 8.05 at z 9.45). Returns (z, dz/dr).
vec2 st_capProfile(float r)
{
   if (r <= 6.5)
   {
      float t = r / 6.5;
      return vec2(11.50 + 0.66 * t * t, 1.32 * t / 6.5);
   }
   if (r <= 7.4)
   {
      float t = (r - 6.5) / 0.9;
      float t2 = t * t;
      float t3 = t2 * t;
      float z = (2.0 * t3 - 3.0 * t2 + 1.0) * 12.16 + (t3 - 2.0 * t2 + t) * 0.9 * 0.203
              + (-2.0 * t3 + 3.0 * t2) * 11.4 + (t3 - t2) * 0.9 * -3.0;
      float dz = ((6.0 * t2 - 6.0 * t) * 12.16 + (3.0 * t2 - 4.0 * t + 1.0) * 0.9 * 0.203
              + (-6.0 * t2 + 6.0 * t) * 11.4 + (3.0 * t2 - 2.0 * t) * 0.9 * -3.0) / 0.9;
      return vec2(z, dz);
   }
   return vec2(9.6 + 3.0 * (8.0 - r), -3.0);
}

// Valve's upper neck flare measured at the stick centre: 4.73 mm radius at z 8.06 opening
// to 7.98 mm at 9.5 mm. Returns (radius, dr/dz).
vec2 st_flareProfile(float z)
{
   float t = max(z - 8.0642, 0.0);
   float decay = exp(-2.907 * t);
   return vec2(4.7285 + 3.3056 * (1.0 - decay), z > 8.0642 ? 9.6095 * decay : 0.0);
}

float st_smoothSlope(float x, float e0, float e1)
{
   float t = clamp((x - e0) / (e1 - e0), 0.0, 1.0);
   return 6.0 * t * (1.0 - t) / (e1 - e0);
}

// Valve's boot is flat at 3.58 mm under the cap, rises to 4.4 mm at the collar and falls to the face.
float st_bootTop(float r)
{
   float rise = smoothstep(8.6, 9.4, r);
   float fall = smoothstep(9.7, 14.2, r);
   return 3.58 + 0.82 * rise - 4.4 * fall;
}

float sdf(vec3 p)
{
   float r = length(p.xy);

   // boot: top profile with its slope, outer wall at 14.45 mm, underside at -1.2 mm
   float bootSlope = 0.82 * st_smoothSlope(r, 8.6, 9.4) - 4.4 * st_smoothSlope(r, 9.7, 14.2);
   float boot = max(max((p.z - st_bootTop(r)) * inversesqrt(1.0 + bootSlope * bootSlope), r - 14.45), -1.2 - p.z);

   // cap: top profile with its slope, cut flat at 9.45 mm; the cone runs on past 8.05 mm
   vec2 profile = st_capProfile(r);
   float cap = max((p.z - profile.x) * inversesqrt(1.0 + profile.y * profile.y), 9.45 - p.z);

   // neck: stem plus upper flare (one profile, z 5.25 to 9.5), and the lower flare down to the boot
   vec2 flare = st_flareProfile(p.z);
   float upper = max((r - flare.x) * inversesqrt(1.0 + flare.y * flare.y), max(5.25 - p.z, p.z - 9.5));
   float s = smoothstep(4.3, 4.7, p.z);
   float slope = mix(1.45, 2.0, s);
   float radius = 6.275 - slope * (p.z - 4.5);
   float lower = max((r - radius) * inversesqrt(1.0 + slope * slope), 2.0 - p.z);

   return min(min(cap, min(upper, lower)), boot);
}
