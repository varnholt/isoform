// the distance to a text in exported code. Some graphics drivers draw nothing at all when a shader's constant tables come
// to 16 KB, so the texts are packed. TEXTS[text] holds how many loops it has and how far it reaches; each loop follows as
// two values: the centre of the circle around it, then the circle's radius and where its pieces start (upper 20 bits) and
// how many they are. A piece is its start, as a share of the reach, and the tangent there, 16 bits a number; it ends where
// the next one starts. A loop whose circle is farther away than the nearest loop can be is left out: it cannot be nearer,
// and x is not inside it, so the result is the same.
vec4 textPiece(uvec2 stored, float reach)
{
   vec4 piece = vec4(stored.x & 65535u, stored.x >> 16, stored.y & 65535u, stored.y >> 16) / 32767.0 - 1.0;
   return vec4(piece.xy * reach, piece.zw);
}

float textDistance(int text, vec2 x)
{
   uvec2 head = TEXTS[text];
   int loops = int(head.x);
   float reach = uintBitsToFloat(head.y);
   float near = 1e9;
   for (int i = 0; i < loops; i++)
   {
      uvec2 centre = TEXTS[text + 1 + 2 * i];
      vec3 bound = uintBitsToFloat(uvec3(centre, TEXTS[text + 2 + 2 * i].x));
      near = min(near, length(x - bound.xy) + bound.z);
   }
   float d = 1e9;
   float s = 1.0;
   for (int i = 0; i < loops; i++)
   {
      uvec2 centre = TEXTS[text + 1 + 2 * i];
      uvec2 rest = TEXTS[text + 2 + 2 * i];
      vec3 bound = uintBitsToFloat(uvec3(centre, rest.x));
      if (length(x - bound.xy) - bound.z > min(near, d))
      {
         continue;
      }
      int first = int(rest.y >> 12);
      int count = int(rest.y & 4095u);
      vec4 piece = textPiece(TEXTS[first], reach);
      vec4 start = piece;
      for (int j = 1; j <= count; j++)
      {
         vec4 next = start;
         if (j < count)
         {
            next = textPiece(TEXTS[first + j], reach);
         }
         outlinePiece(x, piece.xy, piece.zw, next.xy, vec3(piece.xy, 1e9), false, vec2(0.0), d, s);
         piece = next;
      }
   }
   return s * d;
}

