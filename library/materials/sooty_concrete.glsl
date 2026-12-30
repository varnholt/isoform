// @node sooty_concrete
// @name Sooty Concrete
// @category Materials
// @retired
// @order 1112
// @param travel float length 0 label="Travel"
// @param lane float length 1950 label="Lane offset"
// Concrete darkened by years of exhaust. Travel and lane match the Road Tunnel it belongs to.
float sootyConcreteHash(vec2 p)
{
   return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float sootyConcreteNoise(vec2 p)
{
   vec2 i = floor(p);
   vec2 f = p - i;
   f *= f * (3.0 - 2.0 * f);
   return mix(mix(sootyConcreteHash(i), sootyConcreteHash(i + vec2(1.0, 0.0)), f.x), mix(sootyConcreteHash(i + vec2(0.0, 1.0)), sootyConcreteHash(i + 1.0), f.x), f.y);
}

float sootyConcreteFbm(vec2 p)
{
   return sootyConcreteNoise(p) * 0.5 + sootyConcreteNoise(p * 2.1) * 0.25 + sootyConcreteNoise(p * 4.3) * 0.125 + sootyConcreteNoise(p * 9.0) * 0.06;
}

Look material(SurfaceInfo info)
{
   // metres in the tunnel's own frame: x across, y up, z along
   float along = travel * 0.001;
   vec3 q = vec3(-info.position.x, info.position.z, -info.position.y) * 0.001 + vec3(lane * 0.001, 0.0, along);
   q.x += (sin(along * 0.012) - sin(q.z * 0.012)) * 6.0 + 0.072 * cos(along * 0.012) * (q.z - along);
   float grime = sootyConcreteFbm(q.zy * vec2(0.6, 1.7) + q.x * 0.3);
   return Look(vec3(0.33, 0.31, 0.29) * (0.55 + 0.6 * grime) * 0.22, 0.6, 0.0, vec3(0.0), 0.0);
}
