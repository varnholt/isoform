// @node road_tunnel
// @name Road Tunnel
// @category Showcase
// @retired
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

// Which fitting along the tunnel a light path aims at: usually a near one, now and then one far away, so every lamp has a
// chance. This is the chance of the fitting `steps` places away.
const float LAMP_SPREAD = 1.5;

float fittingChance(float steps)
{
   return (atan((steps + 0.5) / LAMP_SPREAD) - atan((steps - 0.5) / LAMP_SPREAD)) / 3.14159265;
}

float fittingArea(float steps, float shows)
{
   const float ROWS = 4.0;
   const float TUBES = 2.0 * (0.15 + 2.0 * 0.06) * 1.24 * 1.0e6;  // undersides and both long sides
   return (shows < 0.5) ? (TUBES * ROWS / fittingChance(steps)) : 0.0;
}

float fittingAt(vec3 p, float moved)
{
   return floor((moved - p.y) * 0.001 / 5.0);
}

// a random point on the underside or a long side of the ceiling lamps: two tubes in each fitting, four rows
vec3 lamp(vec3 p, vec4 random, out vec3 normal, out float area)
{
   float along = travel * 0.001;
   float row = floor(random.x * 4.0);
   float x = ((row < 2.0) ? -1.0 : 1.0) * (2.45 + ((mod(row, 2.0) < 1.0) ? -1.15 : 1.15));
   x += (random.y < 0.5) ? -0.17 : 0.17;
   float around = fract(random.y * 2.0) * 0.27 - 0.135;  // across the underside, then up one of the sides
   float up = max(abs(around) - 0.075, 0.0);
   x += clamp(around, -0.075, 0.075);
   float steps = clamp(round(tan(3.14159265 * (random.z - 0.5)) * LAMP_SPREAD), -200.0, 200.0);
   float z = (fittingAt(p, travel) + steps) * 5.0 + 2.5 + (random.w - 0.5) * 1.24;
   x += tunnelDrift(z, along) - lane * 0.001;
   normal = (up > 0.0) ? vec3(-sign(around), 0.0, 0.0) : vec3(0.0, 0.0, -1.0);
   area = fittingArea(steps, part);
   return vec3(-x, along - z, 4.94 + up) * 1000.0;
}

// what lamp() would have returned as the area for this point of a lamp; it never picks the short ends
float lampArea(vec3 p, vec3 point)
{
   float end = abs(mod((travel - point.y) * 0.001, 5.0) - 2.5);
   return (end < 0.6185) ? fittingArea(fittingAt(point, travel) - fittingAt(p, travel), part) : 0.0;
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
