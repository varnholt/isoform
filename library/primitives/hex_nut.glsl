// @node hex_nut
// @name Hex Nut
// @category Mechanical
// @replaced_by metric_nut
// @param size float scalar 6 min=2 max=20 label="Size (M)"
// @param clearance float length 0.2 min=0 max=1 label="Thread clearance"
// @param chamfered bool scalar 1 label="Chamfered corners"

// ISO 261 coarse pitch for M2..M20
float hex_nut_coarse_pitch(float m)
{
   if (m < 2.25) return 0.4;
   if (m < 2.75) return 0.45;
   if (m < 3.5) return 0.5;
   if (m < 4.5) return 0.7;
   if (m < 5.5) return 0.8;
   if (m < 7.0) return 1.0;
   if (m < 9.0) return 1.25;
   if (m < 11.0) return 1.5;
   if (m < 13.0) return 1.75;
   if (m < 17.0) return 2.0;
   return 2.5;
}

// ISO 4032 width across flats
float hex_nut_across_flats(float m)
{
   if (m < 2.25) return 4.0;
   if (m < 2.75) return 5.0;
   if (m < 3.5) return 5.5;
   if (m < 4.5) return 7.0;
   if (m < 5.5) return 8.0;
   if (m < 7.0) return 10.0;
   if (m < 9.0) return 13.0;
   if (m < 11.0) return 16.0;
   if (m < 13.0) return 18.0;
   if (m < 15.0) return 21.0;
   if (m < 17.0) return 24.0;
   if (m < 19.0) return 27.0;
   return 30.0;
}

// hexagonal prism along Z, h.x = half width across flats, h.y = half height (iq sdHexPrism)
float hex_nut_hex_prism(vec3 q, vec2 h)
{
   vec3 k = vec3(-0.8660254, 0.5, 0.57735);
   q = abs(q);
   q.xy -= 2.0 * min(dot(k.xy, q.xy), 0.0) * k.xy;
   vec2 e = vec2(length(q.xy - vec2(clamp(q.x, -k.z * h.x, k.z * h.x), h.x)) * sign(q.y - h.x), q.z - h.y);
   return min(max(e.x, e.y), 0.0) + length(max(e, 0.0));
}

// infinite threaded rod along Z with the ISO 60 degree profile (same as the bolt node)
float hex_nut_thread(vec3 q, float majorRadius, float pitch)
{
   float minorRadius = majorRadius - 0.6134 * pitch;
   float r = length(q.xy);
   // helical phase: one pitch of axial travel per turn; t = axial distance from the crest centre
   float u = q.z / pitch - atan(q.y, q.x) / 6.28318530718;
   float t = abs(fract(u) - 0.5) * pitch;
   // flanks rise 1 / tan(30 deg) = 1.732 radially per axial mm, with a pitch/8 crest flat
   float surface = clamp(majorRadius - 1.7320508 * (t - 0.0625 * pitch), minorRadius, majorRadius);
   // inside the core the thread depth fades out with r, which keeps the angular gradient bounded at the axis
   float depth = surface - minorRadius;
   float f = r - minorRadius - min(r / max(minorRadius, 1e-5), 1.0) * depth;
   // gradient: 1 radially, 1.732 axially, 1.732 * lead / minorRadius around the axis
   float lead = pitch / (6.28318530718 * max(minorRadius, 1e-5));
   float lipschitz = sqrt(4.0 + 3.0 * lead * lead);
   return max(f / lipschitz, r - majorRadius);
}

float sdf(vec3 p)
{
   // rests on z = 0, axis Z; height 0.8 d as in ISO 4032
   float m = clamp(size, 2.0, 20.0);
   float pitch = hex_nut_coarse_pitch(m);
   float flats = hex_nut_across_flats(m);
   float height = 0.8 * m;
   vec3 q = p - vec3(0.0, 0.0, 0.5 * height);

   float body = hex_nut_hex_prism(q, vec2(0.5 * flats, 0.5 * height));
   if (chamfered != 0)
   {
      // 30 degree chamfer cone touching the flats on both faces
      body = max(body, 0.5 * (length(q.xy) - 0.5 * flats) + 0.8660254 * (abs(q.z) - 0.5 * height));
   }
   // the clearance moves the whole thread profile outwards so a printed bolt fits
   float hole = hex_nut_thread(p, 0.5 * m + clearance, pitch);
   return max(body, -hole);
}
