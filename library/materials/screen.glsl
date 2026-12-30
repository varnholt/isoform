// @node screen
// @name Game Screen
// @category Materials
// @retired
// @order 95
// @param brightness float scalar 1.0 min=0 max=2
// A lit handheld display showing a dark game-library page: sidebar of cover tiles, a ringed planet over a
// sunset horizon, mountain ridges, a download bar and a green play button. Coordinates are in millimetres.
float screen_fill(float d, float aa)
{
   return 1.0 - smoothstep(-aa, aa, d);
}

float screen_hash21(vec2 p)
{
   p = fract(p * vec2(123.34, 456.21));
   p += dot(p, p + 45.32);
   return fract(p.x * p.y);
}

float screen_rect(vec2 p, vec2 c, vec2 hs, float r, float aa)
{
   return screen_fill(sdRoundBox2(p - c, hs, r), aa);
}

Look material(SurfaceInfo info)
{
   vec2 p = info.local.xy;
   const float AA = 0.28;
   vec3 col = mix(vec3(0.012, 0.018, 0.042), vec3(0.028, 0.048, 0.095), smoothstep(-47.0, 47.0, p.y));

   // ---- sidebar -----------------------------------------------------------
   float side = screen_rect(p, vec2(-56.5, -1.5), vec2(18.2, 45.0), 1.2, AA);
   col = mix(col, vec3(0.022, 0.032, 0.064), side);
   col = mix(col, vec3(0.055, 0.072, 0.125), screen_rect(p, vec2(-56.5, 38.5), vec2(15.5, 1.9), 1.0, AA));
   col = mix(col, vec3(0.45, 0.56, 0.8), screen_rect(p, vec2(-68.2, 38.5), vec2(0.9, 0.9), 0.9, AA));

   for (int i = 0; i < 6; i++)
   {
      float fi = float(i);
      float y = 29.0 - fi * 12.2;
      bool sel = i == 2;
      vec3 rowCol = sel ? vec3(0.085, 0.145, 0.27) : vec3(0.040, 0.055, 0.095);
      col = mix(col, rowCol, screen_rect(p, vec2(-56.5, y), vec2(16.2, 5.2), 0.8, AA));
      if (sel)
      {
         col = mix(col, vec3(0.25, 0.72, 1.0), screen_rect(p, vec2(-71.9, y), vec2(0.7, 4.3), 0.7, AA));
      }
      // cover tile: two-tone art, split horizontally with a small highlight dot
      vec3 c1;
      if (i == 0) c1 = vec3(0.95, 0.32, 0.10);
      else if (i == 1) c1 = vec3(0.10, 0.65, 0.82);
      else if (i == 2) c1 = vec3(0.62, 0.30, 0.96);
      else if (i == 3) c1 = vec3(0.95, 0.76, 0.20);
      else if (i == 4) c1 = vec3(0.28, 0.84, 0.40);
      else c1 = vec3(0.92, 0.25, 0.46);
      float tile = screen_rect(p, vec2(-66.5, y), vec2(3.8, 3.8), 0.8, AA);
      vec3 tileCol = mix(c1 * 0.32, c1, smoothstep(y - 3.8, y + 2.0, p.y));
      tileCol = mix(tileCol, c1 * 1.15, screen_fill(length(p - vec2(-64.8, y + 1.3)) - 1.1, AA));
      col = mix(col, tileCol, tile);
      col = mix(col, vec3(0.90, 0.94, 1.0), screen_rect(p, vec2(-56.2, y + 1.7), vec2(7.8, 0.78), 0.35, AA));
      col = mix(col, vec3(0.42, 0.52, 0.70), screen_rect(p, vec2(-57.0, y - 1.3), vec2(5.2, 0.42), 0.25, AA) * 0.85);
   }

   // ---- hero banner -------------------------------------------------------
   float hero = screen_rect(p, vec2(20.0, -2.0), vec2(54.0, 45.0), 0.7, AA);
   vec3 sky = mix(vec3(1.0, 0.68, 0.26), vec3(1.0, 0.48, 0.15), smoothstep(-13.0, -4.0, p.y));
   sky = mix(sky, vec3(0.88, 0.26, 0.26), smoothstep(-5.0, 1.0, p.y));
   sky = mix(sky, vec3(0.48, 0.10, 0.42), smoothstep(1.0, 9.0, p.y));
   sky = mix(sky, vec3(0.16, 0.07, 0.38), smoothstep(9.0, 21.0, p.y));
   sky = mix(sky, vec3(0.025, 0.035, 0.19), smoothstep(21.0, 36.0, p.y));
   // horizon haze and sun halo
   vec2 sunPos = vec2(44.0, 3.0);
   float sd = length(p - sunPos);
   sky += vec3(1.0, 0.52, 0.18) * exp(-sd * sd / 260.0) * 0.42;
   sky += vec3(1.0, 0.66, 0.32) * exp(-sd * sd / 42.0) * 0.55;
   float sunMask = screen_fill(sd - 7.0, AA);
   vec3 sunCol = mix(vec3(1.0, 0.95, 0.72), vec3(1.0, 0.64, 0.22), smoothstep(6.6, 0.0, sd));
   sky = mix(sky, sunCol, sunMask);

   // stars
   vec2 cell = floor(p / 4.2);
   vec2 f = fract(p / 4.2) - 0.5;
   float rnd = screen_hash21(cell);
   float star = screen_fill(length(f - (vec2(screen_hash21(cell + 3.1), screen_hash21(cell + 7.7)) - 0.5) * 0.55) - (0.05 + 0.05 * rnd), 0.035);
   star *= step(0.52, rnd) * smoothstep(11.0, 22.0, p.y);
   sky = mix(sky, vec3(0.95, 0.96, 1.0), star * 0.9);

   // ringed planet
   vec2 pq = p - vec2(5.0, 22.0);
   float pd = length(pq);
   float planet = screen_fill(pd - 6.6, AA);
   vec3 pcol = mix(vec3(0.99, 0.88, 0.82), vec3(0.80, 0.42, 0.62), smoothstep(-6.0, 6.0, pq.x + pq.y));
   pcol = mix(pcol, vec3(0.62, 0.28, 0.55), screen_fill(abs(pq.y + 1.5) - 0.55, AA) * 0.5);
   sky = mix(sky, pcol, planet);
   // ring: ellipse in a tilted frame
   vec2 rq = mat2(0.94, -0.34, 0.34, 0.94) * pq;
   rq.y /= 2.6;
   float rr = abs(length(rq) - 10.4);
   float ringMask = screen_fill(rr - 0.42, AA) * step(length(pq), 14.5);
   float front = step(pq.y, 0.0);
   ringMask *= mix(0.0, 1.0, max(front, 1.0 - planet));
   sky = mix(sky, vec3(1.0, 0.86, 0.68), ringMask * 0.92);

   // far mountains
   float fx = p.x + 34.0;
   float m1 = 12.0 + 6.5 * abs(fract(fx * 0.045 + 0.2) - 0.5)
            + 4.0 * abs(fract(fx * 0.105 + 0.65) - 0.5)
            + 2.2 * abs(fract(fx * 0.19 + 0.1) - 0.5);
   float y1 = -22.0 + m1;
   float far = screen_fill(p.y - y1, AA) * step(-15.0, p.y);
   sky = mix(sky, vec3(0.13, 0.055, 0.24), far);
   // near mountains
   float m2 = 9.0 + 7.0 * abs(fract(fx * 0.032 + 0.72) - 0.5)
            + 3.4 * abs(fract(fx * 0.085 + 0.18) - 0.5)
            + 1.8 * abs(fract(fx * 0.16 + 0.5) - 0.5);
   float y2 = -27.0 + m2;
   float near = screen_fill(p.y - y2, AA) * step(-22.0, p.y);
   sky = mix(sky, vec3(0.035, 0.018, 0.075), near);

   // water / foreground with light streaks
   float ground = screen_fill(p.y + 31.0, AA);
   vec3 water = mix(vec3(0.018, 0.022, 0.065), vec3(0.055, 0.025, 0.11), smoothstep(-47.0, -30.0, p.y));
   float streak = screen_fill(abs(p.y + 34.0 + 0.7 * sin(p.x * 0.3)) - 0.35, AA);
   water = mix(water, vec3(1.0, 0.56, 0.24), streak * exp(-(p.x - 44.0) * (p.x - 44.0) / 55.0) * 0.85);
   float streak2 = screen_fill(abs(p.y + 39.0 + 0.5 * sin(p.x * 0.17 + 1.5)) - 0.28, AA);
   water = mix(water, vec3(0.55, 0.34, 0.85), streak2 * exp(-(p.x - 20.0) * (p.x - 20.0) / 340.0) * 0.55);
   float streak3 = screen_fill(abs(p.y + 42.5) - 0.24, AA);
   water = mix(water, vec3(0.95, 0.42, 0.3), streak3 * 0.45);
   sky = mix(sky, water, ground);

   // title bars and copy lines
   sky = mix(sky, vec3(0.97, 0.98, 1.0), screen_rect(p, vec2(-2.0, -8.2), vec2(18.0, 1.8), 0.9, AA));
   sky = mix(sky, vec3(1.0, 0.78, 0.42), screen_rect(p, vec2(-7.5, -13.0), vec2(13.5, 1.1), 0.6, AA));
   sky = mix(sky, vec3(0.82, 0.86, 0.96) * 0.9, screen_rect(p, vec2(-18.0, -19.5), vec2(11.0, 0.45), 0.3, AA) * 0.8);
   sky = mix(sky, vec3(0.65, 0.70, 0.86) * 0.9, screen_rect(p, vec2(-22.0, -21.8), vec2(7.0, 0.42), 0.3, AA) * 0.75);

   // download strip and green play button
   sky = mix(sky, vec3(0.78, 0.82, 0.92), screen_rect(p, vec2(12.0, -37.0), vec2(12.0, 0.5), 0.3, AA) * 0.8);
   sky = mix(sky, vec3(0.32, 0.9, 0.5), screen_rect(p, vec2(6.0, -40.0), vec2(6.0, 0.4), 0.3, AA));
   sky = mix(sky, vec3(0.10, 0.13, 0.22), screen_rect(p, vec2(12.0, -42.0), vec2(22.5, 0.45), 0.3, AA));
   sky = mix(sky, vec3(0.22, 0.74, 1.0), screen_rect(p, vec2(1.5, -42.0), vec2(12.0, 0.45), 0.3, AA));
   float play = screen_rect(p, vec2(57.0, -38.0), vec2(13.0, 4.5), 1.8, AA);
   sky = mix(sky, vec3(0.17, 0.78, 0.36), play);
   float tri = screen_fill(max(abs(p.x - 56.2) * 0.95 + (p.y + 38.0) * 1.15 - 2.7, abs(p.y + 38.0) - 2.1), AA);
   sky = mix(sky, vec3(0.96, 1.0, 0.97), tri * play);
   sky = mix(sky, vec3(0.96, 1.0, 0.97), screen_rect(p, vec2(62.0, -38.0), vec2(3.2, 0.6), 0.3, AA));

   // avatar row top right of hero
   for (int i = 0; i < 4; i++)
   {
      float fi = float(i);
      vec2 ac = vec2(59.0 - fi * 5.6, 30.0);
      vec3 acol = (i == 0) ? vec3(0.92, 0.56, 0.3) : (i == 1) ? vec3(0.35, 0.66, 0.92) : (i == 2) ? vec3(0.76, 0.46, 0.86) : vec3(0.45, 0.86, 0.56);
      sky = mix(sky, acol, screen_fill(length(p - ac) - 2.1, AA));
      sky = mix(sky, vec3(0.10, 0.15, 0.30), screen_rect(p, ac + vec2(0.0, 3.0), vec2(2.1, 0.55), 0.3, AA));
   }

   col = mix(col, sky, hero);

   // ---- top status bar ----------------------------------------------------
   float bar = screen_rect(p, vec2(0.0, 44.3), vec2(74.2, 2.7), 0.8, AA);
   col = mix(col, vec3(0.022, 0.028, 0.05), bar * 0.9);
   col = mix(col, vec3(0.85, 0.9, 1.0), screen_fill(length(p - vec2(-69.5, 44.3)) - 1.1, AA));
   col = mix(col, vec3(0.72, 0.80, 0.95) * 0.9, screen_rect(p, vec2(-63.5, 44.3), vec2(4.0, 0.42), 0.3, AA) * 0.8);
   col = mix(col, vec3(0.55, 0.65, 0.85) * 0.9, screen_rect(p, vec2(-56.5, 44.3), vec2(3.0, 0.42), 0.3, AA) * 0.7);
   col = mix(col, vec3(0.55, 0.65, 0.85) * 0.9, screen_rect(p, vec2(-49.5, 44.3), vec2(2.4, 0.42), 0.3, AA) * 0.7);
   // wifi, battery, clock on the right
   col = mix(col, vec3(0.85, 0.9, 1.0), screen_fill(length(p - vec2(53.0, 43.7)) - 0.6, AA));
   for (int i = 0; i < 3; i++)
   {
      float r = 1.2 + float(i) * 1.1;
      float arc = screen_fill(abs(length(p - vec2(53.0, 43.6)) - r) - 0.26, AA);
      arc *= step(43.8, p.y) * screen_fill(p.y - (44.2 + float(i) * 0.35), AA);
      col = mix(col, vec3(0.85, 0.9, 1.0), arc * 0.9);
   }
   col = mix(col, vec3(0.5, 0.58, 0.72), screen_rect(p, vec2(62.5, 44.3), vec2(3.1, 1.4), 0.6, AA));
   col = mix(col, vec3(0.35, 0.95, 0.5), screen_rect(p, vec2(62.5, 44.3), vec2(2.3, 0.9), 0.35, AA));
   col = mix(col, vec3(0.85, 0.9, 1.0), screen_rect(p, vec2(70.0, 44.3), vec2(2.1, 0.65), 0.3, AA) * 0.9);

   // slight vignette and screen-edge falloff
   float vig = smoothstep(0.0, 0.35, min(75.5 - abs(p.x), 47.0 - abs(p.y)) / 40.0);
   col *= 0.55 + 0.45 * vig;

   float glowOut = brightness;
   return Look(col * 0.16, 0.10, 0.0, col * glowOut * 0.82, 0.0);
}
