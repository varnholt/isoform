// @node succulent
// @name Succulent
// @category Organic
// @order 1040
// @create radius(radius)
// @param radius float length 60 min=1 label="Radius"
// @param leaves float count 46 min=5 max=80 label="Leaves"
// @param leaf_width float scalar 0.23 min=0.05 max=0.6 label="Leaf width"
// @param plumpness float scalar 0.062 min=0.01 max=0.25 label="Plumpness"
// @param openness float scalar 0.8 min=0 max=1 label="Openness"
// @param curl float scalar 0.28 min=-0.5 max=1 label="Curl"
// A rosette like an echeveria's: every leaf sits a golden angle further round than the one before, old ones lie open, young
// ones stand closed in the middle. Stands on z = 0. The Succulent Leaf material colours the leaves' tips and rims.
float sdf(vec3 p)
{
   float d = 1e5;
   float rim = 0.0;
   float leaf = 0.0;
   float count = floor(leaves + 0.5);
   float bound = length(p - vec3(0.0, 0.0, 0.2 * radius)) - 1.15 * radius;
   if (bound > 0.3 * radius)
   {
      surface_part = 1.0;
      return bound;
   }
   for (int i = 0; i < 80; i++)
   {
      if (float(i) >= count)
      {
         break;
      }
      float age = (float(i) + 0.5) / count;  // 0 the youngest, 1 the oldest
      float wild = fract(sin(float(i) * 12.9898) * 43758.5453) - 0.5;
      float around = float(i) * 2.39996323 + 0.10 * wild;
      float lift_angle = mix(1.50, mix(0.9, 0.12, openness), pow(age, 0.62)) + 0.10 * wild;
      float size = radius * mix(0.16, 1.0, pow(age, 0.72)) * (1.0 + 0.10 * wild);

      vec2 q = vec2(cos(around) * p.x + sin(around) * p.y, cos(around) * p.y - sin(around) * p.x);
      float x = q.x - 0.035 * radius * age;
      float z = p.z - radius * mix(0.13, 0.05, age);
      // along the leaf, across it and out of its upper face, as shares of its length
      vec3 l = vec3(cos(lift_angle) * x + sin(lift_angle) * z, q.y, cos(lift_angle) * z - sin(lift_angle) * x) / size;
      // a leaf far away cannot be the nearest one
      if ((length(l - vec3(0.5, 0.0, 0.05)) - 0.66) * size > d)
      {
         continue;
      }
      float t = clamp(l.x, 0.0, 1.0);
      l.z -= curl * t * t * 0.55 + 0.9 * l.y * l.y;
      // spoon shaped: slim at the stem, widest at two thirds, drawn into a small point
      float wide = leaf_width * (0.42 + 0.58 * smoothstep(0.0, 0.66, t));
      float thick = plumpness * (0.75 + 0.45 * smoothstep(0.0, 0.6, t));
      float closing = max(l.x - 0.58, 0.0) / 0.42;  // 0 along the blade, 1 at the tip
      vec2 e = vec2(l.y, l.z - 0.2 * thick);
      vec2 axes = vec2(wide, thick);
      float k = sqrt(dot(e / axes, e / axes) + pow(closing, 1.7));
      vec3 slope = vec3(e / (axes * axes), 0.85 * pow(closing, 0.7) / 0.42);
      float section = k * (k - 1.0) / max(length(slope), 1e-3);
      float one = ((l.x < 0.0) ? length(vec2(l.x, max(section, 0.0))) : section) * size;
      if (one < d)
      {
         d = one;
         leaf = float(i);
         rim = max(smoothstep(0.88, 1.0, t), 0.6 * smoothstep(0.86, 1.02, abs(l.y) / (wide * sqrt(max(1.0 - pow(closing, 1.7), 0.02)))) * smoothstep(0.35, 0.85, t));
      }
   }
   // whole part: the leaf's number; the rest: how close to its tip or rim
   surface_part = 1.0 + leaf + 0.98 * rim;
   return 0.55 * d;
}
