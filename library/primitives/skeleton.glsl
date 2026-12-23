// @node skeleton
// @name Skeleton
// @category Organic
// @order 200
// @param balls balls length 0 0 12 12 -1  0 0 42 9 0 label="Balls"
// @param blend float length 4 min=0 label="Blend radius"
// A tree of balls, like ZBrush's ZSpheres: every ball but the first hangs from an earlier ball, and a tapered round
// link joins the two. Each ball is [x, y, z, radius, parent index]. The links come built from the balls
// (src/core/skeleton.cpp), each with a sphere around it, and are blended with the smooth minimum of radius blend.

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

float sdf(vec3 p)
{
   int n = ballListLinkCount(balls);
   float d = 1e9;
   for (int i = 0; i < n; ++i)
   {
      vec4 a;
      vec4 b;
      vec4 bound;
      ballListLink(balls, i, a, b, bound);
      // farther than the nearest link so far plus the blend: this link changes nothing, so it is not measured
      if (length(p - bound.xyz) - bound.w >= d + blend)
      {
         continue;
      }
      float link = skeletonRoundCone(p, a, b);
      // iq's polynomial smooth minimum, as smin in shaders/sdf.glsl
      float h = (blend > 0.0) ? (max(blend - abs(d - link), 0.0) / blend) : 0.0;
      d = min(d, link) - h * h * blend * 0.25;
   }
   return d;
}
