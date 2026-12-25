float sampledVolume(sampler3D volume, vec3 p, vec3 origin, vec3 samples, float cell)
{
   vec3 last = origin + (samples - 1.0) * cell;
   vec3 q = clamp(p, origin, last);
   vec3 coord = (q - origin) / cell;
   float d = texture(volume, (coord + 0.5) / samples).r;
   float near_surface = 1.0 - smoothstep(1.5 * cell, 2.5 * cell, abs(d));
   if (near_surface > 0.0)
   {
      vec3 i = floor(coord);
      vec3 f = coord - i;
      vec3 f2 = f * f;
      vec3 f3 = f2 * f;
      vec3 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0;
      vec3 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
      vec3 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
      vec3 w3 = f3 / 6.0;
      vec3 g0 = w0 + w1;
      vec3 g1 = w2 + w3;
      vec3 t0 = (i - 1.0 + w1 / g0 + 0.5) / samples;
      vec3 t1 = (i + 1.0 + w3 / g1 + 0.5) / samples;
      float c000 = texture(volume, vec3(t0.x, t0.y, t0.z)).r;
      float c100 = texture(volume, vec3(t1.x, t0.y, t0.z)).r;
      float c010 = texture(volume, vec3(t0.x, t1.y, t0.z)).r;
      float c110 = texture(volume, vec3(t1.x, t1.y, t0.z)).r;
      float c001 = texture(volume, vec3(t0.x, t0.y, t1.z)).r;
      float c101 = texture(volume, vec3(t1.x, t0.y, t1.z)).r;
      float c011 = texture(volume, vec3(t0.x, t1.y, t1.z)).r;
      float c111 = texture(volume, vec3(t1.x, t1.y, t1.z)).r;
      float z0 = g0.y * (g0.x * c000 + g1.x * c100) + g1.y * (g0.x * c010 + g1.x * c110);
      float z1 = g0.y * (g0.x * c001 + g1.x * c101) + g1.y * (g0.x * c011 + g1.x * c111);
      d = mix(d, g0.z * z0 + g1.z * z1, near_surface);
   }
   return d + length(p - q);
}

