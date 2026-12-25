// @node road_tunnel
// @name Road Tunnel
// @category Showcase
// @order 1101
// @param part float count 0 choices="Tunnel|Escape signs" label="Shows"
// @param travel float length 0 label="Travel"
// @param lane float length 1950 label="Lane offset"
// An endless two-lane motorway tunnel along Y, 10 m wide and 5 m high, with the road on the XY plane. Travel slides it
// towards +Y past whatever stands at the origin, so animating one number makes a car drive. The
// escape signs are a second Road Tunnel at the same place. The Part mask gives each part its own material: 1 concrete,
// 2 road, 3 wall panels, 4 metal, 5 lamps; for the signs 1 plate, 2 arrow.
float tunnelBox(vec3 p, vec3 b)
{
   p = abs(p) - b;
   return length(max(p, 0.0)) + min(max(p.x, max(p.y, p.z)), 0.0);
}

float tunnelHash(vec2 p)
{
   return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float tunnelNoise(vec2 p)
{
   vec2 i = floor(p);
   vec2 f = p - i;
   f *= f * (3.0 - 2.0 * f);
   return mix(
      mix(tunnelHash(i), tunnelHash(i + vec2(1.0, 0.0)), f.x), mix(tunnelHash(i + vec2(0.0, 1.0)), tunnelHash(i + 1.0), f.x), f.y
   );
}

// the tunnel winds gently from side to side
float tunnelBend(float z)
{
   return sin(z * 0.012) * 6.0;
}

// how far the tunnel has left the straight line that runs along it at the origin, so a car there faces down the road
float tunnelDrift(float z, float along)
{
   return tunnelBend(z) - tunnelBend(along) - 0.072 * cos(along * 0.012) * (z - along);
}

// a random point on the ceiling lamps near p: two tubes in each fitting, four rows, up to three fittings away
vec3 lamp(vec3 p, vec4 random, out vec3 normal, out float area)
{
   const float FITTINGS = 7.0;
   const float ROWS = 4.0;
   float along = travel * 0.001;
   float near = floor((along - p.y * 0.001) / 5.0);
   float row = floor(random.x * ROWS);
   float x = ((row < 2.0) ? -1.0 : 1.0) * (2.45 + ((mod(row, 2.0) < 1.0) ? -1.15 : 1.15));
   float tube = (random.y < 0.5) ? -0.17 : 0.17;
   x += tube + (fract(random.y * 2.0) - 0.5) * 0.15;
   float z = (near + floor(random.z * FITTINGS) - 3.0) * 5.0 + 2.5 + (random.w - 0.5) * 1.24;
   x += tunnelDrift(z, along) - lane * 0.001;
   normal = vec3(0.0, 0.0, -1.0);
   area = (part < 0.5) ? (2.0 * 0.15 * 1.24 * FITTINGS * ROWS * 1.0e6) : 0.0;
   return vec3(-x, along - z, 4.94) * 1000.0;
}

float sdf(vec3 p)
{
   // metres, Y up, driving towards +Z
   float along = travel * 0.001;
   vec3 q = vec3(-p.x, p.z, -p.y) * 0.001 + vec3(lane * 0.001, 0.0, along);
   q.x -= tunnelDrift(q.z, along);
   vec3 h = vec3(abs(q.x), q.yz);
   float d;
   if (part > 0.5)
   {
      // a green plate, and the arrow and bar standing a little out of it
      float z = mod(q.z, 45.0) - 12.0;
      d = tunnelBox(vec3(h.x - 4.8, q.y - 2.5, z), vec3(0.09, 0.2, 0.4));
      vec2 u = vec2(abs(z), q.y - 2.5);
      float mark = max(d - 0.003, min(max(u.x - 0.26, abs(u.y) - 0.05), max(u.x - 0.07, abs(u.y - 0.1) - 0.1)));
      surface_part = (mark < d) ? 2.0 : 1.0;
      return min(d, mark) * 1000.0;
   }
   d = min(5.0 - q.y, 4.95 - h.x);                                                      // ceiling and side walls
   d = min(d, tunnelBox(vec3(h.x - 5.0, q.y, 0.0), vec3(0.75, 0.16, 1.0)) - 0.02);      // kerb
   surface_part = 1.0;
   if (q.y < d)
   {
      d = q.y;
      surface_part = 2.0;
   }
   float other = max(4.86 + 0.012 * sin(q.z * 9.0) + 0.05 * tunnelNoise(q.zy * vec2(0.9, 0.35)) - h.x, q.y - 3.9);
   if (other < d)
   {
      d = other;
      surface_part = 3.0;
   }
   other = tunnelBox(vec3(h.x - 5.0, q.y - 3.95, 0.0), vec3(0.22, 0.05, 1.0));          // cable duct
   float z = mod(q.z, 60.0) - 30.0;
   float fan = length(vec2(h.x - 4.35, q.y - 4.35)) - 0.33;
   other = min(other, max(max(fan, -0.05 - fan), abs(z) - 0.9));                        // jet fans
   if (other < d)
   {
      d = other;
      surface_part = 4.0;
   }
   // two tubes in each fitting, four rows, every 5 m
   z = mod(q.z, 5.0) - 2.5;
   float x = abs(h.x - 2.45) - 1.15;
   other = tunnelBox(vec3(abs(x) - 0.17, q.y - 4.97, z), vec3(0.075, 0.03, 0.62));
   if (other < d)
   {
      d = other;
      surface_part = 5.0;
   }
   return d * 1000.0;
}
