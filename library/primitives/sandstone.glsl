// @node sandstone
// @name Sandstone Block
// @category Nature
// @order 1201
// @create base(size.x, size.y) height(size.z)
// @param size vec3 length 300 200 110 min=1 label="Size"
// @param layer float length 14 min=0.5 label="Layer height"
// @param worn float scalar 0.5 min=0 max=1 label="Worn"
// @param cracks float scalar 0.5 min=0 max=1 label="Cracks"
// @param seed float scalar 1 min=0 max=100 step=1 label="Shape"
// A weathered block of layered sandstone: a rounded, uneven slab whose softer layers have worn back between the hard ones,
// with a few open joints and a rough skin. Every Shape number gives another block. Centred on the origin.
float sdf(vec3 p)
{
   vec3 h = 0.5 * size;
   float small = min(h.x, min(h.y, h.z));
   float round_edge = small * mix(0.15, 0.7, worn);
   float reach = 0.30 * small + layer;
   vec3 own = vec3(seed * 17.3, seed * 5.1, seed * 11.7);
   vec3 q = p / small + own;
   vec3 a = abs(p) - h + round_edge;
   float box = length(max(a, 0.0)) + min(max(a.x, max(a.y, a.z)), 0.0) - round_edge;
   if (box > 2.5 * reach)
   {
      return 0.75 * (box - reach);
   }
   // no straight faces: the whole block bulges and is broken off at slanting planes
   float d = box + 0.34 * small * (noise(q * 0.9) - 0.35) + 0.12 * small * (noise(q * 2.3) - 0.5);
   for (int i = 0; i < 4; i++)
   {
      float turn = 1.7 * float(i) + 6.28 * fract(sin((seed + float(i)) * 12.9898) * 43758.5453);
      vec3 plane = normalize(vec3(cos(turn), sin(turn), 0.55 * sin(turn * 2.7)));
      float at = dot(abs(plane), h) * mix(0.72, 0.92, fract(sin((seed + float(i)) * 78.233) * 43758.5453));
      float cut = dot(p, plane) - at;
      float k = 0.18 * small;
      float s = max(k - abs(d - cut), 0.0) / k;
      d = max(d, cut) + 0.25 * k * s * s;
   }
   // the layers: hard ones stand out as ledges; they dip and swell a little
   float bed = (p.z + 0.10 * p.x + 0.35 * layer * noise(q * 1.6)) / layer + own.x;
   float ledge = noise(vec3(bed, 0.5, 0.5)) + 0.45 * noise(vec3(bed * 2.7, 3.5, 0.5));
   d += 0.55 * layer * (0.75 - ledge) * mix(0.6, 1.2, noise(q * 1.1 + 40.0));
   // open joints
   float joint = abs(noise(vec3(q.xy * 0.8, 0.25 * q.z) + 60.0) - 0.5);
   d += cracks * 0.40 * layer * (1.0 - smoothstep(0.0, 0.035, joint));
   // the skin: pits and grit
   d += 0.10 * layer * fbm(p / (0.35 * layer) + own) + 0.16 * layer * smoothstep(0.62, 0.8, noise(p / (0.6 * layer) + own));
   return 0.55 * d;
}
