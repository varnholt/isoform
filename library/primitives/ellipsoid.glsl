// @node ellipsoid
// @name Ellipsoid
// @category More Shapes
// @create radius(radii.x/radii.y) height(radii.z)
// @param radii vec3 length 15 10 7 min=0.001
float sdf(vec3 p)
{
   // iq's bound-corrected ellipsoid approximation
   float k0 = length(p / radii);
   float k1 = length(p / (radii * radii));
   return k0 * (k0 - 1.0) / max(k1, 1e-9);
}

// the perimeter of an ellipse with these half axes (Ramanujan's second approximation)
float ellipsoidPerimeter(float a, float b)
{
   float h = (a - b) * (a - b) / max((a + b) * (a + b), 1.0e-9);
   return 0.5 * surface_tau * (a + b) * (1.0 + 3.0 * h / (10.0 + sqrt(4.0 - 3.0 * h)));
}

// how fast a point moves over the surface along a meridian, per unit of the angle t from the pole: the meridian is
// taken as the ellipse of the mean radius across the axis and the radius along it
float ellipsoidMeridianSpeed(float t, float across, float along)
{
   return length(vec2(across * cos(t), along * sin(t)));
}

// the length of that meridian from the pole to the angle t (Simpson's rule; the speed is smooth, so few steps do)
float ellipsoidMeridianLength(float t, float across, float along)
{
   const int steps = 8;
   float h = t / float(steps);
   float sum = ellipsoidMeridianSpeed(0.0, across, along) + ellipsoidMeridianSpeed(t, across, along);
   for (int i = 1; i < steps; i++)
   {
      sum += ((i % 2 == 1) ? 4.0 : 2.0) * ellipsoidMeridianSpeed(float(i) * h, across, along);
   }
   return sum * h / 3.0;
}

// the axis (0 x, 1 y, 2 z) the rows go round: the long one of an egg, as it is worked from tip to tip, or the short one
// of a flat disc, as it is worked from the middle out; z when the radii are equal
int ellipsoidRowAxis(vec3 radii)
{
   vec3 r = max(radii, vec3(1.0e-3));
   float shortest = min(r.x, min(r.y, r.z));
   float longest = max(r.x, max(r.y, r.z));
   float middle = r.x + r.y + r.z - shortest - longest;
   if (longest - shortest < 1.0e-3 * longest)
   {
      return 2;
   }
   // an egg stands out by its long radius, a disc by its short one; z wins a tie
   float picked = (longest / middle >= middle / shortest) ? longest : shortest;
   return (r.z == picked) ? 2 : ((r.x == picked) ? 0 : 1);
}

// Rows go round the axis ellipsoidRowAxis picks. The seam lies on the back (+y), or underneath when the rows go
// round y.
SurfaceCoordinates coordinates(vec3 p)
{
   vec3 q = p;
   vec3 r = radii;
   int axis = ellipsoidRowAxis(radii);
   if (axis == 0)
   {
      q = p.zyx;
      r = radii.zyx;
   }
   else if (axis == 1)
   {
      q = vec3(p.x, -p.z, -p.y);
      r = radii.xzy;
   }
   r = max(r, vec3(1.0e-3));
   // the angle from the pole at -z on the ellipsoid scaled to a ball, which is where the rows lie
   vec3 u = q / r;
   float t = acos(clamp(-u.z / max(length(u), 1.0e-6), -1.0, 1.0));
   float across = 0.5 * (r.x + r.y);
   float perimeter = ellipsoidPerimeter(r.x, r.y);
   return SurfaceCoordinates(
      0.0,
      ellipsoidMeridianLength(t, across, r.z),
      ellipsoidMeridianLength(0.5 * surface_tau, across, r.z),
      surfaceAround(u.xy),
      perimeter * sin(t),
      perimeter * cos(t) / max(ellipsoidMeridianSpeed(t, across, r.z), 1.0e-6)
   );
}
