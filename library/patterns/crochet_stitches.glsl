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
// (SurfaceCoordinates: Sphere, Ellipsoid, Capsule, Skeleton) the rows go round each part's own axis from a small magic
// ring at one end to the other end; on other shapes they go round the axis picked in Rows around, projected from a
// sphere around the layer's origin. Every stitch is two plump legs of twisted yarn leaning apart from its bottom; the
// legs fill the fabric, press against their neighbours and stack on the stitch below, and a soft groove parts the rows.
// Twist winds plies around the yarn, fuzz adds the fine hairs of cotton. Stitch size is the width of one stitch in mm.

const float crochet_tau = 6.2831853;

// the higher of two heights, with a wide rounded fold where two loops of yarn press against each other
float crochetFold(float a, float b)
{
   float k = 0.2;
   float m = max(k - abs(a - b), 0.0) / k;
   return max(a, b) + m * m * k * 0.25;
}

// the height of one leg of a stitch: a plump bean of twisted yarn from bottom to top (mm), 0 outside it
float crochetLeg(vec2 point, vec2 bottom, vec2 top, float half_width, float twist_amount)
{
   vec2 centre = 0.5 * (bottom + top);
   vec2 along = top - bottom;
   float half_length = 0.5 * length(along);
   along /= max(2.0 * half_length, 1.0e-6);
   vec2 local = point - centre;
   float a = dot(local, along) / half_length;
   float b = dot(local, vec2(-along.y, along.x)) / half_width;
   float d2 = a * a + b * b;
   if (d2 >= 1.0)
   {
      return 0.0;
   }
   // round and full, as soft yarn is: the dome only falls off near its edge
   float dome = pow(1.0 - d2, 0.5);
   // the plies wind round the yarn, so they cross the leg in slanted stripes
   float ply = 0.5 + 0.5 * cos(crochet_tau * (1.2 * a + 0.7 * b));
   return dome * (1.0 - 0.7 * twist_amount * (1.0 - ply));
}

// The stitches of one row. u counts stitches around the ring (0..count), y is the height in the row (mm). A row holds
// a whole number of stitches; the last one, at the seam, takes up what is left of count, so a count that changes a
// little within a row only moves the seam stitch. Every stitch shows as a V of two legs that lean apart from its
// bottom; the legs fill the stitch and press against their neighbours and against the next row, so only small holes
// are left where the rows meet between two stitches.
float crochetRow(float u, float y, float row, float count, float width, float row_height, float twist_amount)
{
   float stitches = max(1.0, floor(count + 0.5));
   float column = min(floor(u), stitches - 1.0);
   // the yarn of the row lies under the legs
   float height = 0.25;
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
      // every stitch is worked a little differently: its place, lean, size and fullness
      float shift = 0.12 * (surfaceHash(seed) - 0.5);
      float lean = 0.18 + 0.14 * (surfaceHash(seed + 5.9) - 0.5);
      float size = 0.88 + 0.24 * surfaceHash(seed + 11.3);
      float fullness = 0.82 + 0.18 * surfaceHash(seed + 23.1);
      vec2 point = vec2((at - c) / span - shift, y / row_height);
      // in stitch units across, row units up; the legs are measured in mm so they stay round
      vec2 scale = vec2(width, row_height);
      float half_width = 0.3 * width * size;
      float left = crochetLeg(point * scale, vec2(0.46, 0.04) * scale, vec2(0.04 + lean, 0.97) * scale, half_width, twist_amount);
      float right = crochetLeg(point * scale, vec2(0.54, 0.04) * scale, vec2(0.96 + lean, 0.97) * scale, half_width, twist_amount);
      // the loops on top of the stitch below lie along the row: a braid the legs grow out of, which fills the gap
      // between two Vs
      float braid = crochetLeg(
         point * scale, vec2(-0.2 + lean, 0.02) * scale, vec2(1.2 + lean, 0.06) * scale, 0.24 * row_height * size, twist_amount
      );
      // the legs rise smoothly from the yarn around them; where they meet, only a shallow groove parts them
      height = crochetFold(height, fullness * (0.25 + 0.5 * braid));
      height = crochetFold(height, fullness * (0.25 + 0.75 * left));
      height = crochetFold(height, fullness * (0.25 + 0.75 * right));
      // the small hole where two stitches and the row below meet
      vec2 hole = (point - vec2(0.0, 0.0)) * scale;
      height -= 0.3 * exp(-dot(hole, hole) / (0.04 * width * width));
   }
   // the rows read first: a groove parts each row from the next, deeper than the one between two stitches
   float t = clamp(y / row_height, 0.0, 1.0);
   return height * (0.62 + 0.38 * pow(sin(3.14159 * t), 0.5));
}

// the height a pulled-tight magic ring settles at: the middle height of a row of stitches
const float crochet_closed_ring_height = 0.5;

// the magic ring a part starts from, or the last ring that closes it, pulled tight: its first stitches run out from a
// hole too small to see, level with the rows around it. v counts rows from that end, around runs 0..1 round it.
float crochetEndRing(float v, float around)
{
   float spokes = 0.5 + 0.5 * cos(crochet_tau * (6.0 * around + 0.3 * v));
   return mix(0.3, 0.42 + 0.25 * spokes, smoothstep(0.05, 0.6, v));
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
   // the first and last rounds are worked into a magic ring pulled tight: their few stitches run out from a hole too
   // small to see. They fade to the middle height of a row, not to a dip, so no dot or swirl stands out at the ends.
   float end = min(v, rows - v);
   return mix(crochet_closed_ring_height, height, smoothstep(0.0, 1.2, end));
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
         height = crochetFold(height, crochetEndRing(v, around));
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
