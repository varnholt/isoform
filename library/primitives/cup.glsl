// @node cup
// @name Cup
// @category More Shapes
// @param radius float length 15 min=0.001
// @param cut float length 3 label="Rim height"
// @param thickness float length 1.5 min=0
// @param rim float length 3 min=0 label="Rim radius"
// @create radius(radius) height(cut)
//
// A bowl cut from a hollow ball, open towards +z, with a rolled rim: a crocheted ear, a cap, a shell. The rim lies at
// the height 'cut' (0 is a half ball, towards 'radius' it closes up) and is a ring of 'rim' radius, so it can be
// thicker than the wall.

// the rim circle in the (distance from the axis, height) plane
vec2 cupRimCentre(float ball_radius, float rim_height)
{
   float r = max(ball_radius, 1.0e-3);
   float h = clamp(rim_height, -r, r);
   return vec2(sqrt(r * r - h * h), h);
}

// whether a point (distance from the axis, height) lies beyond the cone from the centre through the rim, where the
// nearest part of the cup is the rim
bool cupBeyondRim(vec2 q, vec2 rim_centre)
{
   return (rim_centre.y * q.x) < (rim_centre.x * q.y);
}

float sdf(vec3 p)
{
   // iq's cut hollow sphere, with a ring of its own radius smoothed onto the rim
   vec2 q = vec2(length(p.xy), p.z);
   vec2 c = cupRimCentre(radius, cut);
   float shell = (cupBeyondRim(q, c) ? length(q - c) : abs(length(q) - radius)) - thickness;
   float ring = length(q - c) - rim;
   float k = max(rim - thickness, 1.0e-3);
   float h = clamp(0.5 + 0.5 * (ring - shell) / k, 0.0, 1.0);
   return mix(ring, shell, h) - k * h * (1.0 - h);
}

// Worked like a crocheted circle laid into a bowl: the rows start at the bottom of the outside, go round the z axis up
// to the rim, over the rim and down the inside to its bottom. The seam lies on the back (+y).
SurfaceCoordinates coordinates(vec3 p)
{
   vec2 q = vec2(length(p.xy), p.z);
   vec2 c = cupRimCentre(radius, cut);
   float r = max(radius, 1.0e-3);
   float rim_angle = acos(clamp(-c.y / r, -1.0, 1.0));  // from the bottom pole to the rim
   float rim_turn = max(rim, thickness);                // the radius the rows take over the rim
   float outside_length = rim_angle * r;
   float length_total = 2.0 * outside_length + 0.5 * surface_tau * rim_turn;
   float around = surfaceAround(p.xy);
   if (cupBeyondRim(q, c))
   {
      // over the rim: the angle from the outward normal at the rim through the way up the outside to the inward one
      vec2 outward = c / r;
      vec2 upward = vec2(-outward.y, outward.x);
      vec2 v = q - c;
      float turn = clamp(atan(dot(v, upward), dot(v, outward)), 0.0, 0.5 * surface_tau);
      // the row's distance from the axis changes with the rim point's: c + rim_turn * (outward cos + upward sin)
      float axis_distance = c.x + rim_turn * (outward.x * cos(turn) + upward.x * sin(turn));
      float growth = surface_tau * (-outward.x * sin(turn) + upward.x * cos(turn));
      return SurfaceCoordinates(0.0, outside_length + turn * rim_turn, length_total, around, surface_tau * axis_distance,
                                growth);
   }
   float polar = acos(clamp(-q.y / max(length(q), 1.0e-6), -1.0, 1.0));
   float ring = surface_tau * r * sin(polar);
   if (length(q) >= r)
   {
      return SurfaceCoordinates(0.0, polar * r, length_total, around, ring, surface_tau * cos(polar));
   }
   return SurfaceCoordinates(0.0, length_total - polar * r, length_total, around, ring, -surface_tau * cos(polar));
}
