// @node steam_deck_stick
// @name Deck Thumbstick
// @category Showcase
// @order 1004
// Thumbstick with concave cap (dish 11.50 mm centre to 12.16 mm rim), gap ring and flared collar.
// Local frame: origin at the stick centre on the front face, z out of the screen.
float st_stickTop(float r)
{
   if (r <= 6.5)
   {
      float t = r / 6.5;
      return 11.50 + 0.66 * t * t;
   }
   float t = clamp((r - 6.5) / 1.65, 0.0, 1.0);
   return 8.56 + 3.6 * sqrt(max(1.0 - t * t, 0.0));
}

float st_extrude(float d2, float w, float a0, float a1, float r)
{
   vec2 q = vec2(d2 + r, abs(w - 0.5 * (a0 + a1)) - 0.5 * (a1 - a0) + r);
   return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float sdf(vec3 p)
{
   float r = length(p.xy);
   float base = st_extrude(r - 9.4, p.z, -1.0, 3.58, 0.05);
   float topCol = 4.5 * (1.0 - smoothstep(0.0, 1.0, (r - 9.2) / 5.2));
   float collar = max(max(r - 14.45, 8.95 - r), max((p.z - topCol) * 0.45, -1.5 - p.z));
   float cap = max(max(r - 8.15, (p.z - st_stickTop(r)) * 0.45), 3.3 - p.z);
   return min(base, min(collar, cap));
}
