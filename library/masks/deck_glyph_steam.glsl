// @node deck_glyph_steam
// @name Deck STEAM Text
// @category Masks
// @retired
// @order 123
// Block capital STEAM wordmark on the wide pill. Local frame of the STEAM pill object.
float mask(SurfaceInfo info)
{
   vec2 p = info.local.xy;
   const float T = 0.115;
   float d = 1e9;
   // S
   vec2 q = p - vec2(-3.0, 0.0);
   d = min(d, sdSegment2(q, vec2(0.5, 0.95), vec2(-0.5, 0.95)) - T);
   d = min(d, sdSegment2(q, vec2(-0.5, 0.95), vec2(-0.5, 0.05)) - T);
   d = min(d, sdSegment2(q, vec2(-0.5, 0.05), vec2(0.5, 0.05)) - T);
   d = min(d, sdSegment2(q, vec2(0.5, 0.05), vec2(0.5, -0.95)) - T);
   d = min(d, sdSegment2(q, vec2(0.5, -0.95), vec2(-0.5, -0.95)) - T);
   // T
   q = p - vec2(-1.5, 0.0);
   d = min(d, sdSegment2(q, vec2(-0.55, 0.95), vec2(0.55, 0.95)) - T);
   d = min(d, sdSegment2(q, vec2(0.0, 0.95), vec2(0.0, -0.95)) - T);
   // E
   q = p - vec2(0.0, 0.0);
   d = min(d, sdSegment2(q, vec2(-0.5, 0.95), vec2(-0.5, -0.95)) - T);
   d = min(d, sdSegment2(q, vec2(-0.5, 0.95), vec2(0.5, 0.95)) - T);
   d = min(d, sdSegment2(q, vec2(-0.5, 0.0), vec2(0.35, 0.0)) - T);
   d = min(d, sdSegment2(q, vec2(-0.5, -0.95), vec2(0.5, -0.95)) - T);
   // A
   q = p - vec2(1.5, 0.0);
   d = min(d, sdSegment2(q, vec2(-0.55, -0.95), vec2(0.0, 0.95)) - T);
   d = min(d, sdSegment2(q, vec2(0.55, -0.95), vec2(0.0, 0.95)) - T);
   d = min(d, sdSegment2(q, vec2(-0.36, -0.25), vec2(0.36, -0.25)) - T);
   // M
   q = p - vec2(3.0, 0.0);
   d = min(d, sdSegment2(q, vec2(-0.55, -0.95), vec2(-0.55, 0.95)) - T);
   d = min(d, sdSegment2(q, vec2(-0.55, 0.95), vec2(0.0, 0.05)) - T);
   d = min(d, sdSegment2(q, vec2(0.0, 0.05), vec2(0.55, 0.95)) - T);
   d = min(d, sdSegment2(q, vec2(0.55, 0.95), vec2(0.55, -0.95)) - T);
   float ink = smoothstep(0.07, -0.07, d);
   return clamp(ink * smoothstep(0.12, 0.25, info.local.z), 0.0, 1.0);
}
