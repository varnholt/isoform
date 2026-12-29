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
// A broken block of layered sandstone, modelled on photos of the rocks at Cape Leveque: flat fracture faces that meet in
// sharp edges, thin layers that have broken back to different depths, chipped corners, pits and open joints. Worn rounds
// it off. Every Shape number gives another block. Centred on the origin.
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
   vec3 bent = p + 0.10 * small * (vec3(noise(q * 1.3), noise(q * 1.3 + 9.0), noise(q * 1.3 + 23.0)) - 0.5);
   float d = max(abs(bent.x) - h.x, max(abs(bent.y) - h.y, abs(bent.z) - h.z));
   float soft = small * mix(0.015, 0.45, worn * worn);
   for (int i = 0; i < 11; i++)
   {
      vec3 r = fract(sin((seed * 1.37 + float(i)) * vec3(12.9898, 78.233, 37.719)) * 43758.5453);
      float turn = 2.39996 * float(i) + 1.3 * r.x;
      vec3 plane = normalize(vec3(cos(turn), sin(turn), 1.5 * (r.y - 0.45)));
      float cut = dot(bent, plane) - dot(abs(plane), h) * mix(0.58, 0.88, r.z);
      float s = max(soft - abs(d - cut), 0.0) / soft;
      d = max(d, cut) + 0.25 * soft * s * s;
   }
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
   d += 0.42 * layer * step_depth;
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
   d += 0.30 * layer * rough;
   // pits, and open joints right through the layers
   d += 0.20 * layer * smoothstep(0.66, 0.78, noise(p * vec3(1.0, 1.0, 1.8) / (0.45 * layer) + own));
   float joint = abs(noise(vec3(q.xy * 1.1, 0.2 * q.z) + 60.0) - 0.5);
   d += cracks * 0.8 * layer * (1.0 - smoothstep(0.0, 0.022, joint));
   return 0.45 * d;
}
