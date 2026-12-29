// the distance to a text in exported code. TEXTS[text] holds how many loops it has; each loop follows as two values, the
// circle around it and where its pieces start and how many they are. A piece is its start and the tangent there; it ends
// where the next one starts. A loop whose circle is farther away than the nearest loop can be is left out: it cannot be
// nearer, and x is not inside it, so the result is exact.
float textDistance(int text, vec2 x)
{
   int loops = int(TEXTS[text].x + 0.5);
   float near = 1e9;
   for (int i = 0; i < loops; i++)
   {
      vec4 bound = TEXTS[text + 1 + 2 * i];
      near = min(near, length(x - bound.xy) + bound.z);
   }
   float d = 1e9;
   float s = 1.0;
   for (int i = 0; i < loops; i++)
   {
      vec4 bound = TEXTS[text + 1 + 2 * i];
      if (length(x - bound.xy) - bound.z > min(near, d))
      {
         continue;
      }
      vec4 range = TEXTS[text + 2 + 2 * i];
      int first = int(range.x + 0.5);
      int count = int(range.y + 0.5);
      vec4 piece = TEXTS[first];
      vec4 start = piece;
      for (int j = 1; j <= count; j++)
      {
         vec4 next = start;
         if (j < count)
         {
            next = TEXTS[first + j];
         }
         outlinePiece(x, piece.xy, piece.zw, next.xy, vec3(piece.xy, 1e9), false, vec2(0.0), d, s);
         piece = next;
      }
   }
   return s * d;
}

