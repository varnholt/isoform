// @node skeleton
// @name Skeleton
// @category Organic
// @order 200
// @param balls balls length 0 0 12 12 -1  0 0 42 9 0 label="Balls"
// @param blend float length 4 min=0 label="Blend radius"
// A tree of balls, like ZBrush's ZSpheres: every ball but the first hangs from an earlier ball, and a tapered round
// link joins the two. Each ball is [x, y, z, radius, parent index]. The links come built from the balls
// (src/core/skeleton.cpp), each with a sphere around it, so links out of reach are not measured. Links within the
// blend radius of the nearest one are blended with iq's polynomial smooth minimum, each ball once and each link's
// body without its end balls, so a ball where several links meet keeps its radius.

// iq's round cone from a.xyz (radius a.w) to b.xyz (radius b.w); a ball when the ends are the same point
float skeletonRoundCone(vec3 p, vec4 a, vec4 b)
{
   vec3 ba = b.xyz - a.xyz;
   float l2 = dot(ba, ba);
   if (l2 < 1e-8)
   {
      return length(p - a.xyz) - a.w;
   }
   float rr = a.w - b.w;
   float a2 = l2 - rr * rr;
   float il2 = 1.0 / l2;
   vec3 pa = p - a.xyz;
   float y = dot(pa, ba);
   float z = y - l2;
   vec3 c = pa * l2 - ba * y;
   float x2 = dot(c, c);
   float y2 = y * y * l2;
   float z2 = z * z * l2;
   float k = sign(rr) * rr * rr * x2;
   if (sign(z) * a2 * z2 > k)
   {
      return sqrt(x2 + z2) * il2 - b.w;
   }
   if (sign(y) * a2 * y2 < k)
   {
      return sqrt(x2 + y2) * il2 - a.w;
   }
   return (sqrt(x2 * a2 * il2) + y * rr) * il2 - a.w;
}

float skeletonSmoothMin(float a, float b, float k)
{
   float h = max(k - abs(a - b), 0.0) / k;
   return min(a, b) - h * h * k * 0.25;
}

float skeletonSmoothMax(float a, float b, float k)
{
   return -skeletonSmoothMin(-a, -b, k);
}

// the round cone touches each end ball on a circle; returns how far p lies past the plane of each circle, out towards
// the ball (first end, second end)
vec2 skeletonPastEnds(vec3 p, vec4 a, vec4 b)
{
   vec3 ba = b.xyz - a.xyz;
   float l = length(ba);
   float along = dot(p - a.xyz, ba / l);
   float sine = (a.w - b.w) / l;
   return vec2(a.w * sine - along, along - (l + b.w * sine));
}

vec4 skeletonBound(int list, int i)
{
   vec4 a;
   vec4 b;
   vec4 bound;
   ballListLink(list, i, a, b, bound);
   return bound;
}

float sdf(vec3 p)
{
   int n = ballListLinkCount(balls);
   // a link's distance lies within its bounding sphere's distance, plus or minus the sphere's radius
   float m = 1e9;
   for (int i = 0; i < n; ++i)
   {
      vec4 bound = skeletonBound(balls, i);
      m = min(m, length(p - bound.xyz) + bound.w);
   }
   // the nearest link; a link that cannot come nearer than the nearest so far is not measured
   for (int i = 0; i < n; ++i)
   {
      vec4 a;
      vec4 b;
      vec4 bound;
      ballListLink(balls, i, a, b, bound);
      if (length(p - bound.xyz) - bound.w < m)
      {
         m = min(m, skeletonRoundCone(p, a, b));
      }
   }
   if (blend <= 0.0)
   {
      return m;
   }
   // iq's polynomial smooth minimum over every ball and every link's body within the blend radius of the nearest
   // link, starting from the nearest distance. The start takes no order of the links: where two links swap places as
   // the nearest the result stays the same, and a piece that comes within reach starts with no effect. Each ball counts
   // once, and a link's body ends softly where it touches its balls, so a ball where several links meet keeps its
   // radius. The piece the surface belongs to, blended with itself, lowers the distance by a quarter blend, which the
   // end gives back.
   float d = m;
   for (int i = 0; i < n; ++i)
   {
      vec4 a;
      vec4 b;
      vec4 bound;
      ballListLink(balls, i, a, b, bound);
      if (length(p - bound.xyz) - bound.w >= m + blend)
      {
         continue;
      }
      float ball = length(p - b.xyz) - b.w;
      if (any(notEqual(a.xyz, b.xyz)))
      {
         vec2 past = skeletonPastEnds(p, a, b);
         float body = skeletonSmoothMax(skeletonSmoothMax(skeletonRoundCone(p, a, b), past.x, blend), past.y, blend);
         d = skeletonSmoothMin(d, body, blend);
         ball = skeletonSmoothMax(ball, -past.y, blend);
      }
      // the ball stops where the links that hang from it start
      ivec2 children = ballListChildren(balls, i);
      for (int j = children.x; j < children.x + children.y; ++j)
      {
         vec4 c;
         vec4 e;
         vec4 other_bound;
         ballListLink(balls, j, c, e, other_bound);
         if (any(notEqual(c.xyz, e.xyz)))
         {
            ball = skeletonSmoothMax(ball, -skeletonPastEnds(p, c, e).x, blend);
         }
      }
      d = skeletonSmoothMin(d, ball, blend);
   }
   return d + 0.25 * blend;
}

// How the surface is built (SurfaceCoordinates), as src/core/skeletonsurface.h describes it: each part is a chain of
// links crocheted from a magic ring at its tip (the root's part from the root ball), its rows round the links.
// coordinates() gets the ball list written with surfaces, so it reads it with the ballListSurface helpers.

// the ends of link i, near (towards its part's start ring) first, and its axis from near to far
void skeletonSurfaceEnds(int list, int i, out vec4 near, out vec4 far, out vec3 axis)
{
   vec4 a;
   vec4 b;
   ballListSurfaceLink(list, i, a, b);
   bool flip = ballListSurfacePart(list, i).w > 0.5;
   near = flip ? b : a;
   far = flip ? a : b;
   vec3 rest_axis;
   vec3 seam;
   ballListSurfaceFrame(list, i, rest_axis, seam);
   vec3 d = far.xyz - near.xyz;
   axis = (dot(d, d) > 1.0e-8) ? normalize(d) : rest_axis;
}

int skeletonLinkIndex(float value)
{
   return int(floor(value + 0.5));
}

// whether p lies on the second link's side (or, with towards_second false, the first link's side) of the plane that
// halves the bend where two links meet at joint: the plane through the joint whose normal is the sum of both
// directions, as a mitred pipe is cut
bool skeletonPastBend(vec3 p, vec3 joint, vec3 first_axis, vec3 second_axis, bool towards_second)
{
   vec3 miter = first_axis + second_axis;
   if (dot(miter, miter) <= 1.0e-6)
   {
      return false;
   }
   float side = dot(p - joint, miter);
   return towards_second ? (side > 0.0) : (side < 0.0);
}

// the sine of a round cone's taper from near to far
float skeletonTaperSine(vec4 near, vec4 far, float l)
{
   return clamp((near.w - far.w) / max(l, 1.0e-4), -0.999, 0.999);
}

// along (from the ball's middle), ring and its growth on a ball, its pole at -axis; row is the plain row through p as
// a circle (centre, radius)
vec3 skeletonBallProfile(vec3 p, vec4 ball, vec3 axis, out vec4 row)
{
   vec3 v = p - ball.xyz;
   float polar = acos(clamp(-dot(v, axis) / max(length(v), 1.0e-6), -1.0, 1.0));
   row = vec4(ball.xyz - axis * (ball.w * cos(polar)), ball.w * sin(polar));
   return vec3(ball.w * (polar - 0.25 * surface_tau), surface_tau * ball.w * sin(polar), surface_tau * cos(polar));
}

// along from the near ball's middle, ring and its growth near a link: over the near ball, down the cone's side, then
// over the far ball, as a strip of yarn laid along the surface; row is the plain row through p, as on a ball
vec3 skeletonProfile(vec3 p, vec4 near, vec4 far, vec3 axis, out vec4 row)
{
   float l = length(far.xyz - near.xyz);
   if (l < 1.0e-4)
   {
      return skeletonBallProfile(p, near, axis, row);
   }
   float sine = skeletonTaperSine(near, far, l);
   float cosine = sqrt(1.0 - sine * sine);
   vec3 v = p - near.xyz;
   float x = dot(v, axis);
   float radial = length(v - axis * x);
   float side = (x - near.w * sine) * cosine - (radial - near.w * cosine) * sine;
   if (side < 0.0)
   {
      return skeletonBallProfile(p, near, axis, row);
   }
   if (side > l * cosine)
   {
      return skeletonBallProfile(p, far, axis, row) + vec3((near.w - far.w) * asin(sine) + l * cosine, 0.0, 0.0);
   }
   row = vec4(near.xyz + axis * (near.w * sine + side * cosine), near.w * cosine - side * sine);
   return vec3(near.w * asin(sine) + side, surface_tau * row.w, -surface_tau * sine);
}

// how far the blend pushes the surface out past q, a point on a piece of the given part, towards the pieces of other
// parts: the smooth minimum's fillet, at most a quarter of the blend radius (deeper inside another part the row is
// hidden, so the cap only keeps it from counting that part's body)
float skeletonFillet(int list, vec3 q, float part, float blend_radius)
{
   if (blend_radius <= 0.0)
   {
      return 0.0;
   }
   float d = 1e9;
   for (int i = 0; i < ballListLinkCount(list); ++i)
   {
      if (abs(ballListSurfacePart(list, i).x - part) > 0.5)
      {
         vec4 a;
         vec4 b;
         ballListSurfaceLink(list, i, a, b);
         d = min(d, skeletonRoundCone(q, a, b));
      }
   }
   return min(-skeletonSmoothMin(0.0, d, blend_radius), 0.25 * blend_radius);
}

const int skeleton_row_samples = 16;

// the row through p as the blended surface lays it: the plain row's circle pushed out by the fillet at evenly spaced
// points round it. Returns the row's length and p's share of it from the seam, so where a limb blends into the body
// its rows widen with the fillet instead of being stretched round it. Every point of a row measures the same points,
// so the row keeps one length, as a row of stitches keeps one count
vec2 skeletonBlendedRow(int list, vec4 row, vec3 axis, vec3 seam, float around, float part, float blend_radius)
{
   vec3 side = cross(seam, axis);
   float arc = 0.0;
   float length_so_far = 0.0;
   float at = around * float(skeleton_row_samples);
   float previous = 0.0;
   for (int k = 0; k <= skeleton_row_samples; ++k)
   {
      // the direction surfaceAround reads as k / samples: the seam at 0, turning towards -side
      float angle = (float(k) / float(skeleton_row_samples) - 0.5) * surface_tau;
      vec3 direction = -(sin(angle) * side + cos(angle) * seam);
      float radius = row.w + skeletonFillet(list, row.xyz + direction * row.w, part, blend_radius);
      if (k > 0)
      {
         float step_length = 0.5 * (previous + radius);
         float t = clamp(at - float(k - 1), 0.0, 1.0);
         arc += t * (previous + 0.5 * t * (radius - previous));
         length_so_far += step_length;
      }
      previous = radius;
   }
   float step_angle = surface_tau / float(skeleton_row_samples);
   return vec2(length_so_far * step_angle, arc / max(length_so_far, 1.0e-6));
}

// v turned by the smallest rotation that takes the unit vector from onto the unit vector to
vec3 skeletonCarried(vec3 v, vec3 from, vec3 to)
{
   float c = dot(from, to);
   if (c < -0.9999)
   {
      return -v;
   }
   vec3 k = cross(from, to);
   return v * c + cross(k, v) + k * (dot(k, v) / (1.0 + c));
}

SurfaceCoordinates coordinates(vec3 p)
{
   int n = ballListLinkCount(balls);
   if (n <= 0)
   {
      return noSurfaceCoordinates();
   }
   // the nearest piece; a ball that ends a part where it hangs from another counts for that other part
   int nearest = 0;
   float best = 1e9;
   for (int i = 0; i < n; ++i)
   {
      vec4 near;
      vec4 far;
      vec3 axis;
      skeletonSurfaceEnds(balls, i, near, far, axis);
      float d = skeletonRoundCone(p, near, far);
      if (ballListSurfaceLinks(balls, i).w > 0.5)
      {
         float l = length(far.xyz - near.xyz);
         if ((l < 1.0e-4) || (dot(p - near.xyz, axis) > l + far.w * skeletonTaperSine(near, far, l)))
         {
            d += 0.05;
         }
      }
      if (d < best)
      {
         best = d;
         nearest = i;
      }
   }
   int i = ballListSurfaceHost(balls, nearest);
   vec4 near;
   vec4 far;
   vec3 axis;
   skeletonSurfaceEnds(balls, i, near, far, axis);
   // within the part, the link on p's side of the plane that halves the bend at each end, so the rows meet there
   vec4 neighbours = ballListSurfaceLinks(balls, i);
   int previous = skeletonLinkIndex(neighbours.y);
   int next = skeletonLinkIndex(neighbours.z);
   vec4 other_near;
   vec4 other_far;
   vec3 other_axis;
   if (previous >= 0)
   {
      skeletonSurfaceEnds(balls, previous, other_near, other_far, other_axis);
      if (skeletonPastBend(p, near.xyz, other_axis, axis, false))
      {
         i = previous;
         near = other_near;
         far = other_far;
         axis = other_axis;
         next = -1;
      }
   }
   if (next >= 0)
   {
      skeletonSurfaceEnds(balls, next, other_near, other_far, other_axis);
      if (skeletonPastBend(p, far.xyz, axis, other_axis, true))
      {
         i = next;
         near = other_near;
         far = other_far;
         axis = other_axis;
      }
   }
   vec4 part = ballListSurfacePart(balls, i);
   vec3 rest_axis;
   vec3 rest_seam;
   ballListSurfaceFrame(balls, i, rest_axis, rest_seam);
   // the seam as the balls stood, turned with the link when a pose moves it
   vec3 seam = skeletonCarried(rest_seam, rest_axis, axis);
   seam = normalize(seam - axis * dot(seam, axis) + vec3(1.0e-6, 0.0, 0.0));
   vec3 v = p - near.xyz;
   float around = surfaceAround(vec2(dot(v, cross(seam, axis)), dot(v, seam)));
   vec4 row;
   vec3 profile = skeletonProfile(p, near, far, axis, row);
   vec2 blended = skeletonBlendedRow(balls, row, axis, seam, around, part.x, blend);
   around = blended.y;
   if (ballListSurfaceLinks(balls, i).x > 0.5)
   {
      around = fract(1.0 - around);
   }
   return SurfaceCoordinates(part.x, part.y + profile.x, part.z, around, blended.x, profile.z);
}
