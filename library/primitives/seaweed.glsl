// @node seaweed
// @name Dry Seaweed
// @category Nature
// @order 1203
// @param size vec3 length 160 60 10 min=1 label="Size"
// @param strand float length 1.5 min=0.1 label="Strand thickness"
// @param seed float scalar 1 min=0 max=100 step=1 label="Shape"
// A tangle of dried seaweed as the tide leaves it: thin flat strands that cross, curl up and end anywhere. Lay it half into
// the sand (around z = 0).
float sdf(vec3 p)
{
   vec3 h = 0.5 * size;
   vec3 a = abs(p) - h - 3.0 * strand;
   float box = length(max(a, 0.0)) + min(max(a.x, max(a.y, a.z)), 0.0);
   if (box > 4.0 * strand)
   {
      return box;
   }
   float d = 1e5;
   for (int i = 0; i < 12; i++)
   {
      vec4 r = fract(sin((seed * 3.1 + float(i)) * vec4(12.9898, 78.233, 37.719, 93.989)) * 43758.5453);
      float turn = 0.9 * (r.x - 0.5) + ((i % 4 == 3) ? 1.3 : 0.0);
      vec2 q = mat2(cos(turn), -sin(turn), sin(turn), cos(turn)) * (p.xy - vec2(1.1, 1.0) * (r.yz - 0.5) * size.xy * vec2(0.6, 0.7));
      float reach = 0.5 * mix(0.35, 0.8, r.w) * ((i % 4 == 3) ? size.y : size.x);
      float u = q.x / (0.13 * size.x);
      float side = 0.34 * size.y * (noise(vec3(u, r.x * 50.0, seed)) - 0.5) + 0.10 * size.y * (noise(vec3(u * 3.3, r.y * 50.0, seed)) - 0.5);
      float lift = size.z * (noise(vec3(u * 1.4, r.z * 50.0, seed + 5.0)) - 0.35);
      float thick = strand * mix(0.5, 1.25, r.w) * (0.75 + 0.5 * noise(vec3(u * 5.0, r.x * 9.0, 2.0))) * (0.15 + 0.85 * smoothstep(1.0, 0.7, abs(q.x) / reach));
      // a flat ribbon that twists on its way
      float twist = 5.0 * noise(vec3(u * 0.9, r.y * 20.0, 7.0));
      vec2 c = vec2(q.y - side, p.z - lift);
      c = mat2(cos(twist), -sin(twist), sin(twist), cos(twist)) * c;
      float ribbon = length(max(abs(c) - thick * vec2(1.1, 0.12), 0.0)) - 0.18 * thick;
      d = min(d, max(ribbon, abs(q.x) - reach));
   }
   return 0.5 * d;
}
