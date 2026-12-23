// @node skeleton
// @name Skeleton
// @category Organic
// @order 200
// @param balls balls length 0 0 12 12 -1  0 0 42 9 0 label="Balls"
// @param blend float length 4 min=0 label="Blend radius"
// A tree of balls, like ZBrush's ZSpheres: every ball but the first hangs from an earlier ball, and a tapered round
// link joins the two. Each ball is [x, y, z, radius, parent index]. The links come built from the balls
// (src/core/skeleton.cpp), each with a sphere around it, so links out of reach are not measured. Links within the
// blend radius of the nearest one are blended with iq's polynomial smooth minimum.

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
   // iq's polynomial smooth minimum of every link within the blend radius of the nearest one, nearest included,
   // starting from the nearest distance. The start takes no order of the links: where two links swap places as the
   // nearest the result stays the same, and a link that comes within reach starts with no effect. The nearest link
   // blended with itself lowers the distance by a quarter blend, which the end gives back.
   float d = m;
   for (int i = 0; i < n; ++i)
   {
      vec4 a;
      vec4 b;
      vec4 bound;
      ballListLink(balls, i, a, b, bound);
      if (length(p - bound.xyz) - bound.w < m + blend)
      {
         float link = skeletonRoundCone(p, a, b);
         float h = max(blend - abs(d - link), 0.0) / blend;
         d = min(d, link) - h * h * blend * 0.25;
      }
   }
   return d + 0.25 * blend;
}
