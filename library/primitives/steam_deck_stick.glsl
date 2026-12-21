// @node steam_deck_stick
// @name Deck Thumbstick
// @category Showcase
// @order 1004
// Thumbstick with concave cap (dish 11.50 mm centre to 12.16 mm rim), a narrow neck under
// the cap (4.775 mm radius) and a boot that is one surface with the collar.
// Local frame: origin at the stick centre on the front face, z out of the screen.
float st_capTop(float r)
{
   if (r <= 6.5)
   {
      float t = r / 6.5;
      return 11.50 + 0.66 * t * t;
   }
   // The rim falls to 9.6 mm where the cap meets its side at 8.05 mm.
   float t = clamp((r - 6.5) / 1.4, 0.0, 1.0);
   return 9.6 + 2.56 * sqrt(max(1.0 - t * t, 0.0));
}

float st_smin(float a, float b, float k)
{
   float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
   return mix(b, a, h) - k * h * (1.0 - h);
}

float st_smax(float a, float b, float k)
{
   return -st_smin(-a, -b, k);
}

// Valve's boot is flat at 3.58 mm under the cap, rises to 4.4 mm at the collar and falls to the face.
float st_bootTop(float r)
{
   float rise = smoothstep(8.6, 9.4, r);
   float fall = smoothstep(9.7, 14.2, r);
   return 3.58 + 0.82 * rise - 4.4 * fall;
}

// The neck and its two flares, measured from Valve's STL at the stick centre.
float st_neck(float r, float z)
{
   // straight stem from 5.25 mm to 8.0 mm
   float stem = max(r - 4.775, max(5.25 - z, z - 8.0));
   // lower flare: the underside widens from the stem to the boot top (r 7.62 at z 3.575)
   float s = smoothstep(4.3, 4.7, z);
   float slope = mix(1.45, 2.0, s);
   float radius = 6.275 - slope * (z - 4.5);
   float lower = max((r - radius) * inversesqrt(1.0 + slope * slope), 2.0 - z);
   // upper flare: the stem top widens to the cap rim (3.275 mm by 1.5 mm); the exponent fits
   // Valve's profile, which flares faster than an ellipse right above the stem.
   float u = clamp((9.5 - z) / 1.5, 0.0, 1.0);
   float w = max(1.0 - u * u, 1e-4);
   float reach = 3.275 * pow(w, 0.56);
   float slope_up = 3.275 * 0.56 * pow(w, -0.44) * 2.0 * u / 1.5;
   float upper = (r - 4.775 - reach) * inversesqrt(1.0 + slope_up * slope_up);
   upper = max(max(upper, 8.0 - z), z - 9.5);
   return min(min(stem, lower), upper);
}

float sdf(vec3 p)
{
   float r = length(p.xy);
   float boot = max(max(r - 14.45, p.z - st_bootTop(r)), -1.2 - p.z);
   // The cap overhangs the neck; the neck joins the boot from inside, so the three solids
   // cut each other cleanly instead of leaving a sliver at the joint.
   float cap = max(st_smax(r - 8.05, p.z - st_capTop(r), 0.3), 9.45 - p.z);
   return min(min(cap, st_neck(r, p.z)), boot);
}
