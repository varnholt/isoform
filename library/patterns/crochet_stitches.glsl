// @node crochet_stitches
// @name Crochet
// @category Patterns
// @order 20
// @param stitch_size float length 5 min=0.5 label="Stitch size"
// @param axis float count 2 choices=X|Y|Z label="Rows around"
// @param twist float scalar 0.35 min=0 max=1 label="Yarn twist"
// @param fuzz float scalar 0.4 min=0 max=1 label="Fuzz"

// Rows of V-shaped stitches worked in rings, as a crocheted toy is made: each ring has as many stitches as fit around
// it, so the stitches keep their size from the ends to the middle. On shapes that say how their surface is built
// (SurfaceCoordinates: Sphere, Ellipsoid, Capsule, Torus, Skeleton) the rows go round each part's own axis from a small magic ring
// at one end to the other end; on other shapes they go round the axis picked in Rows around, projected from a sphere
// around the layer's origin. Every stitch is two slanted loops of round yarn meeting at the bottom, the loops of one row
// sitting in the Vs of the row below. Twist winds plies around the yarn, fuzz adds the fine hairs of cotton. Stitch
// size is the width of one stitch in mm.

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

// The stitches of one row. u counts stitches around the ring (0..count), y is the height in the row (mm). A row holds
// a whole number of stitches; the last one, at the seam, takes up what is left of count, so a count that changes a
// little within a row only moves the seam stitch.
float crochetRow(float u, float y, float row, float count, float width, float row_height, float twist_amount)
{
   float stitches = max(1.0, floor(count + 0.5));
   float column = min(floor(u), stitches - 1.0);
   // the yarn of the row lies under its stitches, so no holes show between them; a groove parts it from the next row
   float height = 0.35 + 0.35 * smoothstep(0.0, 0.35, y / row_height) * smoothstep(1.0, 0.65, y / row_height);
   for (int dc = -1; dc <= 1; dc++)
   {
      float c = column + float(dc);
      float at = u;
      if (c < 0.0)
      {
         c += stitches;
         at += count;
      }
      else if (c >= stitches)
      {
         c -= stitches;
         at -= count;
      }
      float span = ((c == stitches - 1.0) ? count : (c + 1.0)) - c;
      vec3 seed = vec3(row, c, 3.7);
      // every stitch is worked a little differently: its size, lean and depth
      float jitter = surfaceHash(seed) - 0.5;
      float lean = 0.12 * (surfaceHash(seed + 5.9) - 0.5);
      float size = 0.85 + 0.3 * surfaceHash(seed + 11.3);
      float depth = 0.8 + 0.2 * surfaceHash(seed + 23.1) + 0.1 * (surfaceHash(vec3(row, 0.0, 7.7)) - 0.5);
      vec2 point = vec2((at - c) / span * width, y);
      vec2 bottom = vec2(0.5 * width + 0.08 * jitter * width, 0.1 * row_height);
      vec2 left = vec2((0.2 + lean) * width, 0.92 * row_height);
      vec2 right = vec2((0.8 + lean) * width, 0.92 * row_height);
      float loop_radius = 0.42 * width * size;
      height = crochetFold(height, depth * crochetLoop(point, bottom, left, loop_radius, twist_amount));
      height = crochetFold(height, depth * crochetLoop(point, bottom, right, loop_radius, twist_amount));
   }
   return height;
}

// the magic ring a part starts from, or the last ring that closes it: one round coil of yarn around the end;
// v counts rows from that end
float crochetEndRing(float v)
{
   float coil = 1.0 - abs(v - 0.55) / 0.5;
   return 0.9 * smoothstep(0.0, 0.8, coil);
}

// rows round each part's own axis, laid out on the coordinates the shape gives
float crochetOnParts(SurfaceCoordinates at, float stitch_size, float twist_amount)
{
   // a whole number of rows fits from one end ring to the other
   float rows = max(2.0, floor(at.part_length / (0.85 * stitch_size) + 0.5));
   float row_height = at.part_length / rows;
   float v = at.along / row_height;
   float row = floor(v);
   float height = 0.0;
   for (int dr = SURFACE_LOOP_ZERO - 1; dr <= 1; dr++)
   {
      float r = row + float(dr);
      if ((r < 0.0) || (r >= rows))
      {
         continue;
      }
      if (r < 1.0)
      {
         height = crochetFold(height, crochetEndRing(v));
         continue;
      }
      if (r >= rows - 1.0)
      {
         height = crochetFold(height, crochetEndRing(rows - v));
         continue;
      }
      // the ring through the middle of the row, reached from this point: every point of the row agrees on it, so the
      // row keeps one stitch count; a wider row gets more stitches (increases), a narrower one fewer (decreases)
      float ring = max(at.ring + at.ring_growth * ((r + 0.5) * row_height - at.along), 1.0e-3);
      float count = max(6.0, ring / stitch_size);
      // every stitch sits on the stitch below, so the columns only lean a little from row to row as the spiral climbs.
      // Where rows widen or narrow the columns must shift; they stay put at the front (around 0.5) and shift towards the
      // seam at the back, where a crocheter hides the increases and decreases.
      float front = floor(0.5 * max(1.0, floor(count + 0.5)));
      float u = fract(at.around - 0.5 + (front + 0.12 * r) / count) * count;
      height = crochetFold(height, crochetRow(u, (v - r) * row_height, r, count, ring / count, row_height, twist_amount));
   }
   return height;
}

// rows round an axis of the layer's space, projected from a sphere around its origin
float crochetAroundAxis(vec3 local, int axis_index, float stitch_size, float twist_amount)
{
   vec3 q = (axis_index == 0) ? local.yzx : ((axis_index == 1) ? local.zxy : local);
   float radius = max(length(q), 1.0e-3);
   float row_height = 0.85 * stitch_size;
   float arc = acos(clamp(q.z / radius, -1.0, 1.0)) * radius;
   float around = atan(q.y, q.x) / crochet_tau + 0.5;
   float v = arc / row_height;
   float row = floor(v);
   // the ring is measured on a rounded radius: otherwise a row whose ring holds nearly half a stitch more would flip
   // between two counts from one pixel to the next
   float rounded = (floor(radius / row_height) + 0.5) * row_height;
   float height = 0.0;
   for (int dr = SURFACE_LOOP_ZERO - 1; dr <= 1; dr++)
   {
      float r = row + float(dr);
      if (r < 1.0)
      {
         height = crochetFold(height, crochetEndRing(v));
         continue;
      }
      float ring = rounded * sin(clamp((r + 0.5) * row_height / rounded, 0.0, 3.14159));
      float count = max(6.0, floor(crochet_tau * ring / stitch_size + 0.5));
      // the stitches keep the width of their row's middle, so they do not shrink into a star at the pole
      float width = crochet_tau * max(ring, 0.5 * row_height) / count;
      float u = mod(around * count + 0.12 * r, count);
      height = crochetFold(height, crochetRow(u, (v - r) * row_height, r, count, width, row_height, twist_amount));
   }
   return height;
}

float pattern(SurfaceInfo info)
{
   float height = (info.coordinates.part >= 0.0) ? crochetOnParts(info.coordinates, stitch_size, twist)
                                                 : crochetAroundAxis(info.local, int(axis + 0.5), stitch_size, twist);
   // fuzz: the fine hairs of cotton, a soft fibre texture far smaller than a stitch
   vec3 f = info.local * (1.0 / stitch_size);
   float hairs = noise(f * 6.0) * 0.5 + noise(f * 17.0) * 0.3 + noise(f * 41.0) * 0.2;
   return clamp(height * (1.0 - 0.2 * fuzz) + fuzz * 0.2 * hairs, 0.0, 1.0);
}
