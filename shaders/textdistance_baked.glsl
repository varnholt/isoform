// the distance to a text in exported code. Some graphics drivers draw nothing at all when a shader's constant tables come
// to 16 KB, so the texts are packed and a letter that comes again is stored once. TEXTS[text] holds how many loops the
// text has; each loop follows as two values: the centre of the circle around it, then the circle's radius and where its
// pieces start (upper 20 bits) and how many they are. A piece is its start, from the centre as a share of the radius,
// and the tangent there, 16 bits a number; it ends where the next one starts. A loop whose circle is farther away than
// the nearest loop can be is left out: it cannot be nearer, and x is not inside it, so the result is the same.
vec4 textPiece(uvec2 stored, float radius)
{
   vec4 piece = vec4(stored.x & 65535u, stored.x >> 16, stored.y & 65535u, stored.y >> 16) / 32767.0 - 1.0;
   return vec4(piece.xy * radius, piece.zw);
}

float textDistance(int text, vec2 x)
{
   int loops = int(TEXTS[text].x);
   float near = 1e9;
   for (int i = 0; i < loops; i++)
   {
      vec2 centre = uintBitsToFloat(TEXTS[text + 1 + 2 * i]);
      near = min(near, length(x - centre) + uintBitsToFloat(TEXTS[text + 2 + 2 * i].x));
   }
   float d = 1e9;
   float s = 1.0;
   for (int i = 0; i < loops; i++)
   {
      vec2 from_centre = x - uintBitsToFloat(TEXTS[text + 1 + 2 * i]);
      uvec2 loop = TEXTS[text + 2 + 2 * i];
      float radius = uintBitsToFloat(loop.x);
      if (length(from_centre) - radius > min(near, d))
      {
         continue;
      }
      int first = int(loop.y >> 12);
      int count = int(loop.y & 4095u);
      vec4 piece = textPiece(TEXTS[first], radius);
      vec4 start = piece;
      for (int j = 1; j <= count; j++)
      {
         vec4 next = start;
         if (j < count)
         {
            next = textPiece(TEXTS[first + j], radius);
         }
#ifdef SHADERTOY_EXPORT
         if (distance(piece.xy, next.xy) >= 1e-6)
         {
            outlinePiece(from_centre, piece.xy, piece.zw, next.xy, outlineCurvature(piece.xy, piece.zw, next.xy), d, s);
         }
#else
         outlinePiece(from_centre, piece.xy, piece.zw, next.xy, vec3(piece.xy, 1e9), false, vec2(0.0), d, s);
#endif
         piece = next;
      }
   }
   return s * d;
}

