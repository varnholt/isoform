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
// sphere around the layer's origin. Every row reads as a round roll of yarn; inside it each stitch is a small leaning
// V of two plump legs of twisted yarn that touch at the bottom and fan out to the stitch's edges, with a narrow notch
// between them and a small dark dot between neighbouring Vs.
// Each stitch sits on the stitch below, a little further round as the spiral climbs, so the columns drift diagonally.
// Twist winds plies around the yarn, fuzz adds the fine hairs of cotton. Stitch size is the width of one stitch in mm.

const float crochet_tau = 6.2831853;

// the higher of two heights, blended over a narrow band so two loops of yarn meet in a soft crease, not a seam
float crochetCrease(float a, float b)
{
   float k = 0.08;
   float m = max(k - abs(a - b), 0.0) / k;
   return max(a, b) + m * m * k * 0.25;
}

// the height of one leg of a stitch (0..1, 0 outside it): a plump loop of twisted yarn, round in section and rounded at
// both ends, from its bottom, where it meets the other leg, to its top. Measured in mm so it stays round.
float crochetLeg(vec2 point, vec2 bottom, vec2 top, float half_width, float twist_amount)
{
   vec2 along = top - bottom;
   float leg_length = max(length(along), 1.0e-6);
   along /= leg_length;
   vec2 local = point - bottom;
   float a = dot(local, along) / leg_length;
   if ((a <= 0.0) || (a >= 1.0))
   {
      return 0.0;
   }
   // a plump loop of yarn: thin where it leaves the other leg at the bottom, fullest near its rounded top
   float width = half_width * 1.7 * pow(a, 0.6) * pow(1.0 - a, 0.3);
   float b = dot(local, vec2(-along.y, along.x)) / max(width, 1.0e-6);
   if (abs(b) >= 1.0)
   {
      return 0.0;
   }
   float dome = sqrt(1.0 - b * b) * pow(max(4.0 * a * (1.0 - a), 0.0), 0.15);
   // the plies wind round the yarn, so a few fine slanted stripes cross each leg
   float ply = 0.5 + 0.5 * cos(crochet_tau * (3.0 * a + 1.6 * b));
   return dome * (1.0 - 0.35 * twist_amount * (1.0 - ply));
}

// the round roll of yarn a row of stitches makes: the rows read first as ridges, the Vs as texture inside them
float crochetRidge(float y)
{
   return pow(max(sin(3.14159 * clamp(y, 0.0, 1.0)), 0.0), 0.5);
}

// The stitches of one row. u counts stitches around the ring (0..count), y is the height in the row (mm). A row holds
// a whole number of stitches; the last one, at the seam, takes up what is left of count, so a count that changes a
// little within a row only moves the seam stitch. A single crochet stitch shows as a small V of two plump legs that
// touch at its bottom and fan out to its edges at the top, a narrow notch between them. The hook pulls every stitch the same way, so the whole V leans and
// the fabric shows a diagonal grain. Between the tops of two Vs the hook went in: a small dark dot.
float crochetRow(float u, float y, float row, float count, float width, float row_height, float twist_amount)
{
   float stitches = max(1.0, floor(count + 0.5));
   float column = min(floor(u), stitches - 1.0);
   float up = y / row_height;
   // the roll of the row, low in the groove to the next row
   float height = 0.24 + 0.18 * crochetRidge(up);
   // every stitch leans the same way, a little more or less from row to row
   float notch = 0.0;
   float row_lean = 0.24 + 0.04 * (surfaceHash(vec3(row, 1.3, 7.1)) - 0.5);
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
      // every stitch is worked a little differently: its place, the spread of its legs, size and fullness
      float shift = 0.07 * (surfaceHash(seed) - 0.5);
      float spread = 0.36 + 0.03 * (surfaceHash(seed + 5.9) - 0.5);
      float lean = row_lean + 0.06 * (surfaceHash(seed + 17.7) - 0.5);
      float size = 0.95 + 0.1 * surfaceHash(seed + 11.3);
      float fullness = 0.85 + 0.15 * surfaceHash(seed + 23.1);
      vec2 point = vec2((at - c) / span - shift, up);
      // in stitch units across, row units up; the legs are measured in mm so they stay round
      vec2 scale = vec2(width, row_height);
      float half_width = 0.29 * width * size;
      vec2 bottom = vec2(0.5 - 0.5 * lean, -0.05);
      float top_x = 0.5 + 0.5 * lean;
      float left = crochetLeg(point * scale, (bottom - vec2(0.05, 0.0)) * scale, vec2(top_x - spread, 1.03) * scale, half_width, twist_amount);
      float right = crochetLeg(point * scale, (bottom + vec2(0.05, 0.0)) * scale, vec2(top_x + spread, 1.03) * scale, half_width, twist_amount);
      float roll = 0.74 + 0.26 * crochetRidge(up);
      // two round strands side by side meet in a crease, so each leg keeps its own shading
      float legs = max(left, right);
      height = crochetCrease(height, (0.36 + 0.64 * fullness * legs) * roll);
      // the notch: the narrow slit between the two legs, open at the top, closed where they meet at the bottom
      float slit_x = (point.x - mix(bottom.x, top_x, clamp(up, 0.0, 1.0))) * width;
      float slit = exp(-slit_x * slit_x / (0.01 * width * width)) * smoothstep(0.2, 0.65, up) * (1.0 - smoothstep(0.9, 1.0, up));
      notch = max(notch, slit);
   }
   height *= 1.0 - 0.18 * notch;
   // the small dark hole between the bottoms of two Vs, where the hook went into the row below
   vec2 hole = vec2(fract(u + 0.5 * row_lean + 0.5) - 0.5, up - 0.12) * vec2(width, row_height);
   height *= 1.0 - 0.8 * exp(-dot(hole, hole) / (0.03 * width * width));
   return height;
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
      float u = fract(at.around - 0.5 + (front + 0.3 * r) / count) * count;
      height = max(height, crochetRow(u, (v - r) * row_height, r, count, ring / count, row_height, twist_amount));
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
         height = max(height, crochetEndRing(v, around));
         continue;
      }
      float ring = rounded * sin(clamp((r + 0.5) * row_height / rounded, 0.0, 3.14159));
      float count = max(6.0, floor(crochet_tau * ring / stitch_size + 0.5));
      // the stitches keep the width of their row's middle, so they do not shrink into a star at the pole
      float width = crochet_tau * max(ring, 0.5 * row_height) / count;
      float u = mod(around * count + 0.3 * r, count);
      height = max(height, crochetRow(u, (v - r) * row_height, r, count, width, row_height, twist_amount));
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
