// @node sandstone
// @name Sandstone Block
// @category Nature
// @order 1201
// @create base(size.x, size.y) height(size.z)
// @param size vec3 length 300 200 110 min=1 label="Size"
// @param layer float length 14 min=0.5 label="Layer height"
// @param worn float scalar 0.25 min=0 max=1 label="Worn"
// @param cracks float scalar 0.5 min=0 max=1 label="Cracks"
// @param seed float scalar 1 min=0 max=100 step=1 label="Shape"
// A massive block of sandstone, modelled on photos of the rocks at Cape Leveque: broad, fairly even fracture faces, edges
// that are chipped rather than round, a few layers that stand out where the sea has etched them, a pitted top and a base
// that has worn back. Every Shape number gives another block. Centred on the origin.
float sdf(vec3 p)
{
   vec3 h = 0.5 * size;
   float small = min(h.x, min(h.y, h.z));
   vec3 own = vec3(seed * 17.3, seed * 5.1, seed * 11.7);
   vec3 a = abs(p) - h;
   float box = length(max(a, 0.0)) + min(max(a.x, max(a.y, a.z)), 0.0);
   float reach = 0.10 * small + layer;
   if (box > 2.0 * reach)
   {
      return 0.8 * (box - reach);
   }
   vec3 q = p / small + own;
   // the fracture faces: slanting planes break the corners off the block
   vec3 bent = p + 0.26 * small * (vec3(noise(q * 1.3), noise(q * 1.3 + 9.0), noise(q * 1.3 + 23.0)) - 0.5);
   float d = max(abs(bent.x) - h.x, max(abs(bent.y) - h.y, abs(bent.z) - h.z));
   float soft = small * mix(0.03, 0.55, worn);
   for (int i = 0; i < 8; i++)
   {
      vec3 r = fract(sin((seed * 1.37 + float(i)) * vec3(12.9898, 78.233, 37.719)) * 43758.5453);
      float turn = 2.39996 * float(i) + 1.3 * r.x;
      vec3 plane = normalize(vec3(cos(turn), sin(turn), 1.5 * (r.y - 0.45)));
      float cut = dot(bent, plane) - dot(abs(plane), h) * mix(0.66, 0.93, r.z);
      float s = max(soft - abs(d - cut), 0.0) / soft;
      d = max(d, cut) + 0.25 * soft * s * s;
   }
   // the sea wears the foot back; broad hollows keep the faces from being flat
   d += 0.20 * small * smoothstep(0.1, -1.0, p.z / h.z) + 0.16 * small * (noise(q * 1.1 + 30.0) - 0.4);
   float etched = smoothstep(0.48, 0.66, noise(q * vec3(0.8, 0.8, 1.5) + 70.0));
   // the layers: each broken back by its own amount, with a sharp step to the next; thin ones within the thick ones
   float bed = (p.z + 0.13 * p.x - 0.06 * p.y) / layer + 0.5 * noise(q * 1.4) + own.x;
   float step_depth = 0.0;
   float height = 1.0;
   for (int i = 0; i < 3; i++)
   {
      float number = floor(bed);
      float along = smoothstep(0.0, 0.14, bed - number);
      vec3 where = vec3(q.xy * 1.6 * float(i + 1), 0.0);
      float here = surfaceHash(vec3(number, seed, 1.0)) * (0.4 + noise(where + number * 3.1));
      float before = surfaceHash(vec3(number - 1.0, seed, 1.0)) * (0.4 + noise(where + (number - 1.0) * 3.1));
      step_depth += height * mix(before, here, along);
      bed = bed * 2.7 + 5.3;
      height *= 0.45;
   }
   d += mix(0.07, 0.46, etched) * layer * step_depth;
   // rough broken stone: sharp ridges at ever smaller sizes
   float rough = 0.0;
   float share = 1.0;
   vec3 g = p / (1.6 * layer) + own;
   for (int i = 0; i < 4; i++)
   {
      rough += share * abs(2.0 * noise(g) - 1.0);
      g = g * 2.3 + 4.7;
      share *= 0.5;
   }
   float top = smoothstep(0.45, 0.85, p.z / h.z + 0.3 * (noise(q * 2.0) - 0.5));
   d += mix(0.09, 0.24, max(top, etched)) * layer * rough;
   // chipped edges: where two faces meet, pieces are missing
   vec3 e = abs(bent) / h;
   float edge = smoothstep(0.62, 0.95, e.x + e.y + e.z - max(e.x, max(e.y, e.z)) - min(e.x, min(e.y, e.z)));
   d += 0.55 * layer * edge * smoothstep(0.50, 0.60, noise(p / (1.7 * layer) + own));
   // pits, and open joints right through the layers
   float pitted = smoothstep(0.42, 0.62, noise(q * 1.7 + 90.0)) * mix(0.25, 1.0, top);
   d += 0.42 * layer * pitted * smoothstep(0.56, 0.74, noise(p * vec3(1.0, 1.4, 2.0) / (0.42 * layer) + own));
   float joint = abs(noise(vec3(q.xy * 1.1, 0.2 * q.z) + 60.0) - 0.5);
   d += cracks * 0.8 * layer * (1.0 - smoothstep(0.0, 0.012, joint));
   return 0.45 * d;
}
