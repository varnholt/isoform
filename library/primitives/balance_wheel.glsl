// @node balance_wheel
// @name Balance Wheel
// @category Turning
// @tags watch, clock, escapement, oscillator, flywheel
// @order 2462
// @create radius(radius)
// @param radius float length 16 min=0.5 label="Radius"
// @param rim_width float length 1.6 min=0.05 label="Rim width"
// @param thickness float length 2 min=0.05 label="Thickness"
// @param spokes float count 3 min=1 max=8 label="Spokes"
// @param screws float count 12 min=0 max=40 label="Rim screws"
// @param bore_diameter float length 1.5 min=0 label="Bore diameter"
// The swinging wheel that keeps a watch in time. Pick Turned by: the Escape Anchor, and it swings to and fro, one swing
// for every tick; put a Hairspring on its axle. Without spokes and screws it also makes a plain flywheel.
float sdf(vec3 p)
{
   // axis Z, standing on z = 0
   float z = p.z - 0.5 * thickness;
   float r = length(p.xy);
   float a = atan(p.y, p.x);
   float halfHeight = 0.5 * thickness;
   float hub = 0.5 * bore_diameter + 0.09 * radius;
   vec2 rim = abs(vec2(r - radius + 0.5 * rim_width, z)) - vec2(0.5 * rim_width, halfHeight);
   float d = length(max(rim, 0.0)) + min(max(rim.x, rim.y), 0.0);

   float sector = 6.28318530718 / max(floor(spokes + 0.5), 1.0);
   float turn = mod(a + 0.5 * sector, sector) - 0.5 * sector;
   vec3 bar = abs(vec3(r * cos(turn) - 0.5 * (radius - 0.5 * rim_width), r * sin(turn), z)) -
              vec3(0.5 * (radius - 0.5 * rim_width), 0.05 * radius, 0.55 * halfHeight);
   d = min(d, length(max(bar, 0.0)) + min(max(bar.x, max(bar.y, bar.z)), 0.0));
   vec2 middle = vec2(r - hub, abs(z) - halfHeight);
   d = min(d, length(max(middle, 0.0)) + min(max(middle.x, middle.y), 0.0));

   float count = floor(screws + 0.5);
   if (count > 0.5)
   {
      sector = 6.28318530718 / count;
      turn = mod(a, sector) - 0.5 * sector;
      vec3 q = vec3(r * cos(turn) - radius, r * sin(turn), z);
      float size = min(0.7 * halfHeight, 0.2 * radius * sector);
      vec2 screw = vec2(length(q.yz) - size, abs(q.x - 0.5 * size) - size);
      d = min(d, length(max(screw, 0.0)) + min(max(screw.x, screw.y), 0.0));
   }
   return max(d, 0.5 * bore_diameter - r);
}
