// @node tunnel_panels
// @name Tunnel Panels
// @category Materials
// @retired
// @order 1110
// @param travel float length 0 label="Travel"
// @param lane float length 1950 label="Lane offset"
// Dirty corrugated wall panels, silver with an ochre one in between. Travel and lane match the Road Tunnel they belong to.
float tunnelPanelsHash(vec2 p)
{
   return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float tunnelPanelsNoise(vec2 p)
{
   vec2 i = floor(p);
   vec2 f = p - i;
   f *= f * (3.0 - 2.0 * f);
   return mix(mix(tunnelPanelsHash(i), tunnelPanelsHash(i + vec2(1.0, 0.0)), f.x), mix(tunnelPanelsHash(i + vec2(0.0, 1.0)), tunnelPanelsHash(i + 1.0), f.x), f.y);
}

float tunnelPanelsFbm(vec2 p)
{
   return tunnelPanelsNoise(p) * 0.5 + tunnelPanelsNoise(p * 2.1) * 0.25 + tunnelPanelsNoise(p * 4.3) * 0.125 + tunnelPanelsNoise(p * 9.0) * 0.06;
}

Look material(SurfaceInfo info)
{
   // metres in the tunnel's own frame: x across, y up, z along
   float along = travel * 0.001;
   vec3 q = vec3(-info.position.x, info.position.z, -info.position.y) * 0.001 + vec3(lane * 0.001, 0.0, along);
   q.x += (sin(along * 0.012) - sin(q.z * 0.012)) * 6.0 + 0.072 * cos(along * 0.012) * (q.z - along);
   float grime = tunnelPanelsFbm(q.zy * vec2(0.6, 1.7) + q.x * 0.3);
   vec3 paint = mix(vec3(0.50, 0.50, 0.49), vec3(0.42, 0.28, 0.035), step(0.68, fract(q.z / 11.0)));
   vec3 color = paint * (0.12 + 0.75 * grime) * (0.75 + 0.25 * sin(q.y * 70.0) * sin(q.z * 60.0)) * smoothstep(-0.6, 1.2, q.y);
   color *= (abs(fract(q.z / 2.2) - 0.5) > 0.494) ? 0.3 : 1.0;  // joints
   return Look(color, 0.42, 0.0, vec3(0.0), 0.0);
}
