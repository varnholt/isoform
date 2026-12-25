// @node asphalt
// @name Asphalt
// @category Materials
// @order 1111
// @param travel float length 0 label="Travel"
// @param lane float length 1950 label="Lane offset"
// Dry asphalt worn along the driving direction, with a solid line in the middle and one at each edge. Travel and lane match the
// Road Tunnel it belongs to.
float asphaltHash(vec2 p)
{
   return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float asphaltNoise(vec2 p)
{
   vec2 i = floor(p);
   vec2 f = p - i;
   f *= f * (3.0 - 2.0 * f);
   return mix(mix(asphaltHash(i), asphaltHash(i + vec2(1.0, 0.0)), f.x), mix(asphaltHash(i + vec2(0.0, 1.0)), asphaltHash(i + 1.0), f.x), f.y);
}

float asphaltFbm(vec2 p)
{
   return asphaltNoise(p) * 0.5 + asphaltNoise(p * 2.1) * 0.25 + asphaltNoise(p * 4.3) * 0.125 + asphaltNoise(p * 9.0) * 0.06;
}

Look material(SurfaceInfo info)
{
   // metres in the tunnel's own frame: x across, y up, z along
   float along = travel * 0.001;
   vec3 q = vec3(-info.position.x, info.position.z, -info.position.y) * 0.001 + vec3(lane * 0.001, 0.0, along);
   q.x += (sin(along * 0.012) - sin(q.z * 0.012)) * 6.0 + 0.072 * cos(along * 0.012) * (q.z - along);
   float grain = asphaltNoise(q.xz * 90.0);
   float wear = asphaltFbm(q.xz * vec2(1.6, 0.12));
   float x = abs(q.x);
   vec3 color = vec3(0.034, 0.035, 0.038) * (0.55 + 0.9 * wear) * (0.45 + 1.1 * grain);
   if ((x < 0.085) || (abs(x - 3.95) < 0.07))
   {
      color = vec3(0.62) * (0.65 + 0.4 * grain);
   }
   return Look(color, 0.5, 0.0, vec3(0.0), 0.0);
}
