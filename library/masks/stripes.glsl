// @node stripes
// @name Stripes
// @category Masks
// @tags bands, flames, tiger, zebra, agate, rings
// @order 55
// @param count float count 16 min=1 max=300 label="Stripes"
// @param direction float count 0 choices="Round the shape|Along the shape" label="Direction"
// @param spacing float count 0 choices="Even|Grow with the shape" label="Spacing"
// @param width float scalar 0.5 min=0 max=1 label="Width (share)"
// @param irregularity float scalar 0.5 min=0 max=1 label="Irregularity"
// @param waviness float scalar 0.4 min=0 max=3 label="Waviness"
// @param waves float count 5 min=0.5 max=50 label="Waves"
// @param reach float scalar 1 min=0.05 max=1 label="Reach"
// @param taper float scalar 0.6 min=0 max=1 label="Tapering ends"
// @param middle float angle 0 label="Turn"
// @param branching float scalar 0.3 min=0 max=1 label="Branching"
// @param breaking float scalar 0 min=0 max=1 label="Breaking up"
// @param from float scalar 0 min=0 max=1 label="Begin along the shape"
// @param to float scalar 1 min=0 max=1 label="End along the shape"
// @param fade float scalar 0 min=0 max=1 label="Fade length"
// @param softness float scalar 0.15 min=0 max=1 label="Soft edge"
// @param seed float count 1 min=0 max=999 label="Variation"

// Irregular stripes that follow a shape's own surface: flames on a shell, tiger and zebra stripes, bands in agate or wood.
//   Direction    Round: each stripe is a ring round the shape. Along: it runs from one end of the shape to the other
//   Spacing      Grow with the shape: stripes lie further apart where the shape is thicker, as growth leaves them
//   Reach        how far round (or along) each stripe goes from its middle; 1 meets itself again on the other side
//   Turn         where round the shape the stripes have their middle; 0 is opposite the seam
//   Branching    how many stripes fork towards their ends; Breaking up cuts them into pieces
//   Begin, End   the share of the shape's length that has stripes; over the fade length they get thin and short
// Shapes give their surface coordinates (Growing Spiral, Sphere, Ellipsoid, Capsule, Cup, Skeleton) or get them from a
// Surface Map. On other shapes the stripes lie round the Z axis, Stripes many for each 100 mm.

const float stripes_tau = 6.2831853;
const float stripes_plain_length = 100.0;

// 0..1 along the part, evenly or in steps that grow with the ring round the shape
float stripesPlace(SurfaceCoordinates at, bool growing)
{
   float share = at.along / max(at.part_length, 1.0e-4);
   float start_ring = at.ring - at.ring_growth * at.along;
   float end_ring = start_ring + at.ring_growth * at.part_length;
   float smallest = 0.01 * max(at.ring, max(start_ring, end_ring));
   float grown = log(max(end_ring, smallest) / max(start_ring, smallest));
   if (!growing || (abs(grown) < 0.01))
   {
      return share;
   }
   return clamp(log(max(at.ring, smallest) / max(start_ring, smallest)) / grown, 0.0, 1.0);
}

float mask(SurfaceInfo info)
{
   SurfaceCoordinates at = info.coordinates;
   if (at.part < 0.0)
   {
      at = SurfaceCoordinates(
         0.0, info.local.z + 0.5 * stripes_plain_length, stripes_plain_length, surfaceAround(info.local.xy), length(info.local.xy), 0.0
      );
   }
   bool lengthwise = direction > 0.5;
   float place = stripesPlace(at, spacing > 0.5);
   float round_turn = fract(at.around + middle / stripes_tau);
   float stripes = lengthwise ? max(floor(count + 0.5), 1.0) : count;
   // across counts stripes; aside runs from -1 to 1 along each stripe, 0 at its middle
   float across = lengthwise ? (round_turn * stripes) : (place * stripes);
   float aside = 2.0 * (lengthwise ? place : round_turn) - 1.0;

   // the waves close up round the shape, so no seam shows
   float circle = lengthwise ? (stripes / stripes_tau) : (waves / 3.1416);
   if (!lengthwise && (spacing < 0.5))
   {
      // where the shape closes to a point the rings have no room for waves
      circle *= clamp(at.ring * stripes / (4.0 * max(at.part_length, 1.0e-4)), 0.0, 1.0);
   }
   float line = lengthwise ? (waves * place) : across;
   vec3 field = vec3(circle * vec2(cos(stripes_tau * round_turn), sin(stripes_tau * round_turn)), line);
   across += waviness * (noise(field + seed * 17.3 + at.part * 5.1) + 0.5 * noise(2.3 * field + seed * 7.7) - 0.75);

   float share = lengthwise ? 1.0 : (at.along / max(at.part_length, 1.0e-4));
   float cover = 0.0;
   for (int k = -1; k <= 1; k++)
   {
      float cell = floor(across) + float(k);
      float number = lengthwise ? mod(cell, stripes) : cell;
      vec3 id = vec3(number, at.part, seed);
      float side = (aside < 0.0) ? 3.0 : 5.0;
      float centre = cell + 0.5 + 0.6 * irregularity * (surfaceHash(id + 0.31) - 0.5);
      float half_width = 0.5 * width * (1.0 + irregularity * (surfaceHash(id + 11.7) - 0.6));

      // the stretch of the shape that has stripes: each one stops at its own place
      float own_share = share + 0.5 * fade * irregularity * (surfaceHash(id + 5.3) - 0.5);
      float ramp = max(fade, 1.0e-4);
      float strength = ((from > 0.0) ? clamp((own_share - from) / ramp + 1.0, 0.0, 1.0) : 1.0) *
                       ((to < 1.0) ? clamp((to - own_share) / ramp + 1.0, 0.0, 1.0) : 1.0);

      float own_reach = reach * (1.0 - 0.6 * irregularity * surfaceHash(id + side)) * strength;
      // stripes that go all the way round only end where they taper
      own_reach = ((reach >= 1.0) && (taper <= 0.0) && (strength >= 1.0)) ? 2.0 : own_reach;
      float left = clamp((own_reach - abs(aside)) / max(taper * own_reach, 0.02), 0.0, 1.0);
      half_width *= sqrt(left) * sqrt(left * strength);

      float fork = (surfaceHash(id + side + 23.9) < branching) ? 1.0 : 0.0;
      float fork_start = own_reach * (0.15 + 0.5 * surfaceHash(id + side + 41.3));
      float forked = fork * smoothstep(0.0, 0.35, abs(aside) - fork_start);
      half_width *= 1.0 - 0.45 * forked;
      float piece = noise(vec3(aside * 4.0 + 20.0, number * 3.7, seed + 31.0));
      half_width *= mix(1.0, smoothstep(0.45, 0.65, piece + 0.6 * (1.0 - breaking)), step(1.0e-4, breaking));

      float off = abs(abs(across - centre) - 0.3 * forked) - half_width;
      float edge = max(0.5 * softness * width, 0.01);
      cover = max(cover, (1.0 - smoothstep(-edge, edge, off)) * step(1.0e-3, half_width));
   }
   return cover;
}
