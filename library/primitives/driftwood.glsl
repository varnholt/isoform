// @node driftwood
// @name Driftwood
// @category Nature
// @order 1204
// @param span float length 220 min=1 label="Length"
// @param radius float length 8 min=0.1 label="Radius"
// @param seed float scalar 1 min=0 max=100 step=1 label="Shape"
// A bleached stick along X: crooked, thinner towards one end, with a broken stub, open grain and splintered ends.
float sdf(vec3 p)
{
   float t = clamp(p.x / span + 0.5, 0.0, 1.0);
   vec3 q = p;
   q.yz += span * vec2(0.10, 0.05) * (vec2(noise(vec3(t * 3.0, seed, 1.0)), noise(vec3(t * 3.0, seed, 5.0))) - 0.5) * 2.0;
   float thick = radius * mix(1.15, 0.55, t) * (0.85 + 0.35 * noise(vec3(t * 9.0, seed, 9.0)));
   float around = atan(q.z, q.y);
   float far = length(q.yz) - thick;
   float ends = abs(p.x) - 0.5 * span + 0.9 * radius * noise(vec3(q.yz * 2.2 / radius, seed));
   float d = max(far, ends);
   vec3 b = q - vec3(-0.12 * span, 0.0, 0.0);
   vec3 way = normalize(vec3(0.55, 0.65, 0.5));
   float along = clamp(dot(b, way), 0.0, 3.4 * radius);
   d = min(d, max(length(b - way * along) - 0.42 * radius, dot(b, way) - 3.0 * radius));
   if (d > radius)
   {
      return 0.7 * (d - 0.2 * radius);
   }
   float grain = abs(2.0 * noise(vec3(p.x / (2.6 * radius), cos(around) * 3.2, sin(around) * 3.2 + seed)) - 1.0);
   return 0.6 * (d + 0.13 * radius * (1.0 - smoothstep(0.0, 0.30, grain)) + 0.05 * radius * noise(p * 5.0 / radius));
}
