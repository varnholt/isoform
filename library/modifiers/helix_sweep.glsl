// @node helix_sweep
// @name Helix Sweep
// @category 2D to 3D
// @icon helix
// @param radius float length 15 min=0 label="Helix radius"
// @param pitch float length 10 min=0.01 label="Rise per turn"
// @param turns float scalar 3 min=0.1 max=100 label="Turns"
float lift(vec3 p)
{
   // Profile X = distance from the helix radius, profile Y = height above the centre line.
   // The helix is centred on z = 0.
   float tau = 6.28318530718;
   float rise = max(pitch, 1e-5);
   float half_turns = 0.5 * turns;
   float rad = length(p.xy);
   float a = atan(p.y, p.x);
   // Going around, the centre line climbs rise / tau per radian, so the profile changes up to
   // rise / (tau * r) per mm sideways. Dividing by the gradient length keeps a lower bound;
   // r is held at half the helix radius so marching does not stall near the axis.
   float slope = rise / (tau * max(rad, 0.5 * radius));
   float lip = sqrt(1.0 + slope * slope);
   // the two turns whose centre lines lie just below and above p
   float k0 = floor(p.z / rise - a / tau);
   float d = 1e10;
   for (int i = 0; i < 2; ++i)
   {
      float t = a / tau + k0 + float(i);
      float tc = clamp(t, -half_turns, half_turns);
      if (t == tc)
      {
         d = min(d, profile(vec2(rad - radius, p.z - rise * t)) / lip);
      }
      else
      {
         // past an end: distance to the end face in its half plane through the axis
         vec2 u = vec2(cos(tau * tc), sin(tau * tc));
         float radial = max(dot(p.xy, u), 0.0);
         float off_plane = length(p.xy - u * radial);
         float in_plane = max(profile(vec2(radial - radius, p.z - rise * tc)), 0.0);
         d = min(d, sqrt(off_plane * off_plane + in_plane * in_plane));
      }
   }
   return d;
}
