// @node crochet_stitches
// @name Crochet
// @category Patterns
// @order 20
// @param stitch_size float length 5 min=0.5 label="Stitch size"
// @param axis float count 2 choices=X|Y|Z label="Rows around"
// @param twist float scalar 0.35 min=0 max=1 label="Yarn twist"
// @param fuzz float scalar 0.4 min=0 max=1 label="Fuzz"

// Rows of V-shaped stitches worked in rings around an axis of the layer's space, as a crocheted toy is made: each ring
// has as many stitches as fit around it, so the stitches keep their size from the poles to the middle. Every stitch is
// two slanted loops of round yarn meeting at the bottom, the loops of one row sitting in the Vs of the row below.
// Twist winds plies around the yarn, fuzz adds the fine hairs of cotton. Stitch size is the width of one stitch in mm.

const float crochet_tau = 6.2831853;

// the higher of two heights, with a wide rounded fold where two loops of yarn press against each other
float crochetFold(float a, float b)
{
   float k = 0.2;
   float m = max(k - abs(a - b), 0.0) / k;
   return max(a, b) + m * m * k * 0.25;
}

// the height of one loop of yarn from a to b (mm) at the point, 0 outside it
float crochetLoop(vec2 point, vec2 a, vec2 b, float radius, float twist_amount)
{
   vec2 ab = b - a;
   float t = clamp(dot(point - a, ab) / dot(ab, ab), 0.0, 1.0);
   vec2 off = point - (a + ab * t);
   // a loop is plump in the middle and thinner where it bends into the next stitch
   float r = radius * (0.75 + 0.25 * sin(3.14159 * t));
   float d = length(off) / r;
   if (d >= 1.0)
   {
      return 0.0;
   }
   float across = dot(off, vec2(-ab.y, ab.x)) / (length(ab) * r);
   float ply = 0.5 + 0.5 * cos(crochet_tau * (t * length(ab) / (1.1 * radius) + 1.1 * across));
   // puffy yarn: a round tube that sinks softly into the gaps, with no edge where it meets the next loop
   float puffy = sqrt(1.0 - d * d) * smoothstep(1.0, 0.55, d);
   return puffy * mix(1.0, 0.75 + 0.25 * ply, twist_amount) * (0.85 + 0.15 * sin(3.14159 * t));
}

float pattern(SurfaceInfo info)
{
   int a = int(axis + 0.5);
   vec3 q = (a == 0) ? info.local.yzx : ((a == 1) ? info.local.zxy : info.local);
   float radius = max(length(q), 1.0e-3);
   float row_height = 0.8 * stitch_size;
   float polar = acos(clamp(q.z / radius, -1.0, 1.0));
   // rows are counted by arc length over the surface from the pole, so a cap facing along the axis gets rows of the
   // same height as the sides instead of streaks
   float arc = polar * radius;
   float around = atan(q.y, q.x) / crochet_tau + 0.5;
   float v = arc / row_height;
   float row = floor(v);
   float height = 0.0;
   for (int dr = SURFACE_LOOP_ZERO - 1; dr <= 1; dr++)
   {
      float r = row + float(dr);
      if (r < 1.0)
      {
         // the magic ring the work starts from: one small round coil of yarn around the pole
         float coil = 1.0 - abs(v - 0.5) / 0.45;
         height = crochetFold(height, 0.85 * smoothstep(0.0, 0.7, coil));
         continue;
      }
      // the ring of this row: its distance from the axis at the row's middle, reached over the surface from this point.
      // Each ring holds as many stitches as fit around it, so a wide belly gets more stitches (increases) and a narrow
      // neck fewer (decreases), and every stitch keeps about the stitch size. The ring hardly changes across the row,
      // so the count of a row does not flicker between two values from one pixel to the next
      float ring = max(radius * sin(clamp((r + 0.5) * row_height / radius, 0.0, 3.14159)), 0.5 * row_height);
      float count = max(6.0, floor(crochet_tau * ring / stitch_size + 0.5));
      // the rows are worked as one spiral, so the columns lean a little from row to row, as on a real toy
      float u = around * count + 0.12 * r;
      float width = crochet_tau * ring / count;
      float column = floor(u);
      for (int dc = -1; dc <= 1; dc++)
      {
         float c = column + float(dc);
         vec3 seed = vec3(r, mod(c, count), 3.7);
         // every stitch is worked a little differently: its size, lean and depth
         float jitter = surfaceHash(seed) - 0.5;
         float lean = 0.12 * (surfaceHash(seed + 5.9) - 0.5);
         float size = 0.85 + 0.3 * surfaceHash(seed + 11.3);
         float depth = 0.8 + 0.2 * surfaceHash(seed + 23.1) + 0.1 * (surfaceHash(vec3(r, 0.0, 7.7)) - 0.5);
         vec2 point = vec2((u - c) * width, (v - r) * row_height);
         vec2 bottom = vec2(0.5 * width + 0.08 * jitter * width, 0.0);
         vec2 left = vec2((0.1 + lean) * width, 0.95 * row_height);
         vec2 right = vec2((0.9 + lean) * width, 0.95 * row_height);
         float loop_radius = 0.4 * width * size;
         height = crochetFold(height, depth * crochetLoop(point, bottom, left, loop_radius, twist));
         height = crochetFold(height, depth * crochetLoop(point, bottom, right, loop_radius, twist));
      }
   }
   // fuzz: the fine hairs of cotton, a soft fibre texture far smaller than a stitch
   vec3 f = info.local * (1.0 / stitch_size);
   float hairs = noise(f * 6.0) * 0.5 + noise(f * 17.0) * 0.3 + noise(f * 41.0) * 0.2;
   return clamp(height * (1.0 - 0.2 * fuzz) + fuzz * 0.2 * hairs, 0.0, 1.0);
}
