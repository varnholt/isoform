// @node deck_glyphs
// @name Deck Printed Glyphs
// @category Masks
// @order 140
// Printed button legends: A/B/X/Y, STEAM, the quick access dots, the view and menu icons
float mask_deck_glyph_rb(vec2 p, vec2 b, float r)
{
   vec2 q = abs(p) - b + r;
   return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float mask_deck_glyph_seg(vec2 p, vec2 a, vec2 b)
{
   vec2 pa = p - a;
   vec2 ba = b - a;
   float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
   return length(pa - ba * h);
}

float mask_deck_glyph_letterA(vec2 p, float s)
{
   float d = mask_deck_glyph_seg(p, vec2(-1.25, -1.5) * s, vec2(0.0, 1.5) * s) - 0.3 * s;
   d = min(d, mask_deck_glyph_seg(p, vec2(1.25, -1.5) * s, vec2(0.0, 1.5) * s) - 0.3 * s);
   d = min(d, mask_deck_glyph_seg(p, vec2(-0.72, -0.35) * s, vec2(0.72, -0.35) * s) - 0.3 * s);
   return d;
}

float mask_deck_glyph_letterB(vec2 p, float s)
{
   vec2 q = p / s;
   float d = mask_deck_glyph_seg(q, vec2(-1.0, 1.5), vec2(-1.0, -1.5)) - 0.3;
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.9, 1.5), vec2(0.35, 1.5)) - 0.3);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.35, 1.5), vec2(0.8, 1.1)) - 0.3);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.8, 1.1), vec2(0.8, 0.55)) - 0.3);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.8, 0.55), vec2(0.35, 0.15)) - 0.3);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.9, 0.15), vec2(0.35, 0.15)) - 0.3);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.35, 0.15), vec2(0.95, -0.35)) - 0.3);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.95, -0.35), vec2(0.95, -1.1)) - 0.3);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.95, -1.1), vec2(0.45, -1.5)) - 0.3);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.9, -1.5), vec2(0.45, -1.5)) - 0.3);
   return d * s;
}

float mask_deck_glyph_letterX(vec2 p, float s)
{
   float d = mask_deck_glyph_seg(p, vec2(-1.2, 1.5) * s, vec2(1.2, -1.5) * s) - 0.3 * s;
   d = min(d, mask_deck_glyph_seg(p, vec2(1.2, 1.5) * s, vec2(-1.2, -1.5) * s) - 0.3 * s);
   return d;
}

float mask_deck_glyph_letterY(vec2 p, float s)
{
   float d = mask_deck_glyph_seg(p, vec2(-1.2, 1.5) * s, vec2(0.0, 0.05) * s) - 0.3 * s;
   d = min(d, mask_deck_glyph_seg(p, vec2(1.2, 1.5) * s, vec2(0.0, 0.05) * s) - 0.3 * s);
   d = min(d, mask_deck_glyph_seg(p, vec2(0.0, 0.05) * s, vec2(0.0, -1.5) * s) - 0.3 * s);
   return d;
}

// small block capitals for the STEAM pill (height 1.9 mm)
float mask_deck_glyph_word(vec2 p)
{
   float d = 1e9;
   const float T = 0.115;
   // S at x = -3.0
   vec2 q = p - vec2(-3.0, 0.0);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.5, 0.95), vec2(0.5, 0.05)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.5, 0.95), vec2(-0.5, 0.95)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.5, 0.95), vec2(-0.5, 0.05)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.5, 0.05), vec2(0.5, 0.05)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.5, 0.05), vec2(0.5, -0.95)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.5, -0.95), vec2(-0.5, -0.95)) - T);
   // T at x = -1.5
   q = p - vec2(-1.5, 0.0);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.55, 0.95), vec2(0.55, 0.95)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.0, 0.95), vec2(0.0, -0.95)) - T);
   // E at x = 0
   q = p - vec2(0.0, 0.0);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.5, 0.95), vec2(-0.5, -0.95)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.5, 0.95), vec2(0.5, 0.95)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.5, 0.0), vec2(0.35, 0.0)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.5, -0.95), vec2(0.5, -0.95)) - T);
   // A at x = 1.5
   q = p - vec2(1.5, 0.0);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.55, -0.95), vec2(0.0, 0.95)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.55, -0.95), vec2(0.0, 0.95)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.36, -0.25), vec2(0.36, -0.25)) - T);
   // M at x = 3.0
   q = p - vec2(3.0, 0.0);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.55, -0.95), vec2(-0.55, 0.95)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(-0.55, 0.95), vec2(0.0, 0.05)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.0, 0.05), vec2(0.55, 0.95)) - T);
   d = min(d, mask_deck_glyph_seg(q, vec2(0.55, 0.95), vec2(0.55, -0.95)) - T);
   return d;
}

float mask(SurfaceInfo info)
{
   vec3 p = info.local;
   float ink = 0.0;

   // A/B/X/Y on the domed buttons
   float s = 1.0;
   vec2 q = p.xy - vec2(131.7, 30.85);
   ink = max(ink, smoothstep(0.07, -0.07, mask_deck_glyph_letterA(q, s)) * smoothstep(1.0, 1.3, p.z));
   q = p.xy - vec2(140.45, 39.6);
   ink = max(ink, smoothstep(0.07, -0.07, mask_deck_glyph_letterB(q, s)) * smoothstep(1.0, 1.3, p.z));
   q = p.xy - vec2(122.95, 39.6);
   ink = max(ink, smoothstep(0.07, -0.07, mask_deck_glyph_letterX(q, s)) * smoothstep(1.0, 1.3, p.z));
   q = p.xy - vec2(131.7, 48.35);
   ink = max(ink, smoothstep(0.07, -0.07, mask_deck_glyph_letterY(q, s)) * smoothstep(1.0, 1.3, p.z));

   // STEAM word on the left pill
   q = p.xy - vec2(-97.65, -24.0);
   ink = max(ink, smoothstep(0.07, -0.07, mask_deck_glyph_word(q)) * smoothstep(0.12, 0.25, p.z));

   // quick access dots on the right pill
   q = p.xy - vec2(97.65, -24.0);
   float dots = 1e9;
   dots = min(dots, length(q - vec2(-2.1, 0.0)) - 0.5);
   dots = min(dots, length(q) - 0.5);
   dots = min(dots, length(q - vec2(2.1, 0.0)) - 0.5);
   ink = max(ink, smoothstep(0.07, -0.07, dots) * smoothstep(0.12, 0.25, p.z));

   // view icon: two overlapping screens, left pill
   q = p.xy - vec2(-115.15, 51.9);
   float v1 = abs(mask_deck_glyph_rb(q - vec2(-0.55, 0.25), vec2(0.95, 0.68), 0.28)) - 0.15;
   float v2 = abs(mask_deck_glyph_rb(q - vec2(0.55, -0.25), vec2(0.95, 0.68), 0.28)) - 0.15;
   ink = max(ink, smoothstep(0.06, -0.06, min(v1, v2)) * smoothstep(0.7, 0.9, p.z));

   // menu icon: three bars, right pill
   q = p.xy - vec2(115.15, 51.9);
   float bars = 1e9;
   bars = min(bars, mask_deck_glyph_rb(q - vec2(0.0, 0.62), vec2(1.15, 0.16), 0.16));
   bars = min(bars, mask_deck_glyph_rb(q - vec2(0.0, 0.0), vec2(1.15, 0.16), 0.16));
   bars = min(bars, mask_deck_glyph_rb(q - vec2(0.0, -0.62), vec2(1.15, 0.16), 0.16));
   ink = max(ink, smoothstep(0.06, -0.06, bars) * smoothstep(0.7, 0.9, p.z));

   return clamp(ink, 0.0, 1.0);
}
