// @node steam_deck_stick
// @name Deck Thumbstick
// @category Showcase
// @order 1004
// Thumbstick with concave cap (dish 11.50 mm centre to 12.16 mm rim), boot ring and flared collar.
// The boot and collar are one surface, so no crease runs round the stick as on the earlier model.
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

// Valve's boot is flat at 3.58 mm under the cap, rises to 4.5 mm at the collar and falls to the face.
float st_bootTop(float r)
{
   float rise = smoothstep(8.6, 9.4, r);
   float fall = smoothstep(9.7, 14.2, r);
   return 3.58 + 0.92 * rise - 4.5 * fall;
}

float sdf(vec3 p)
{
   float r = length(p.xy);
   float boot = max(max(r - 14.45, p.z - st_bootTop(r)), -1.2 - p.z);
   // The cap skirt runs down well inside the boot, so the two solids cut each other cleanly
   // instead of leaving a sliver at the joint, and the rim gets a small round.
   float cap = max(st_smax(r - 8.05, p.z - st_capTop(r), 0.3), 2.5 - p.z);
   return min(cap, boot);
}
