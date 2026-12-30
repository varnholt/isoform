// @node deck_abxy_glyphs
// @name Deck A/B/X/Y Glyphs
// @category Masks
// @retired
// @order 120
// Printed A, B, X and Y letters on the face buttons. Local frame of the A/B/X/Y object.
float gx_letterA(vec2 p)
{
   float d = sdSegment2(p, vec2(-1.25, -1.5), vec2(0.0, 1.5)) - 0.3;
   d = min(d, sdSegment2(p, vec2(1.25, -1.5), vec2(0.0, 1.5)) - 0.3);
   d = min(d, sdSegment2(p, vec2(-0.72, -0.35), vec2(0.72, -0.35)) - 0.3);
   return d;
}

float gx_letterB(vec2 p)
{
   float d = sdSegment2(p, vec2(-1.0, 1.5), vec2(-1.0, -1.5)) - 0.3;
   d = min(d, sdSegment2(p, vec2(-0.9, 1.5), vec2(0.35, 1.5)) - 0.3);
   d = min(d, sdSegment2(p, vec2(0.35, 1.5), vec2(0.8, 1.1)) - 0.3);
   d = min(d, sdSegment2(p, vec2(0.8, 1.1), vec2(0.8, 0.55)) - 0.3);
   d = min(d, sdSegment2(p, vec2(0.8, 0.55), vec2(0.35, 0.15)) - 0.3);
   d = min(d, sdSegment2(p, vec2(-0.9, 0.15), vec2(0.35, 0.15)) - 0.3);
   d = min(d, sdSegment2(p, vec2(0.35, 0.15), vec2(0.95, -0.35)) - 0.3);
   d = min(d, sdSegment2(p, vec2(0.95, -0.35), vec2(0.95, -1.1)) - 0.3);
   d = min(d, sdSegment2(p, vec2(0.95, -1.1), vec2(0.45, -1.5)) - 0.3);
   d = min(d, sdSegment2(p, vec2(-0.9, -1.5), vec2(0.45, -1.5)) - 0.3);
   return d;
}

float gx_letterX(vec2 p)
{
   float d = sdSegment2(p, vec2(-1.2, 1.5), vec2(1.2, -1.5)) - 0.3;
   d = min(d, sdSegment2(p, vec2(1.2, 1.5), vec2(-1.2, -1.5)) - 0.3);
   return d;
}

float gx_letterY(vec2 p)
{
   float d = sdSegment2(p, vec2(-1.2, 1.5), vec2(0.0, 0.05)) - 0.3;
   d = min(d, sdSegment2(p, vec2(1.2, 1.5), vec2(0.0, 0.05)) - 0.3);
   d = min(d, sdSegment2(p, vec2(0.0, 0.05), vec2(0.0, -1.5)) - 0.3);
   return d;
}

float mask(SurfaceInfo info)
{
   vec2 q = info.local.xy;
   float ink = smoothstep(0.07, -0.07, gx_letterA(q - vec2(0.0, -8.75)));
   ink = max(ink, smoothstep(0.07, -0.07, gx_letterB(q - vec2(8.75, 0.0))));
   ink = max(ink, smoothstep(0.07, -0.07, gx_letterX(q - vec2(-8.75, 0.0))));
   ink = max(ink, smoothstep(0.07, -0.07, gx_letterY(q - vec2(0.0, 8.75))));
   return clamp(ink * smoothstep(0.9, 1.1, info.local.z), 0.0, 1.0);
}
