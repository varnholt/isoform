// @node watch_wheel
// @name Watch Wheel
// @category Mechanical
// @retired
// @order 1060
// @create radius(radius)
// @param radius float length 40 min=1 label="Radius"
// @param teeth float count 60 min=6 max=240 label="Teeth"
// @param tooth_depth float length 3 min=0 label="Tooth depth"
// @param lean float scalar 0 min=-1 max=1 label="Tooth lean"
// @param rim float length 5 min=0.1 label="Rim width"
// @param spokes float count 5 min=0 max=12 label="Spokes"
// @param spoke_width float length 3 min=0.1 label="Spoke width"
// @param hub float length 7 min=0 label="Hub radius"
// @param thickness float length 3 min=0.1 label="Thickness"
// @param bevel float length 0.5 min=0 label="Bevel"
// A flat wheel of a clockwork: fine pointed teeth, a rim, spokes that flow into it, and a hub. 0 spokes makes a solid
// wheel, a leaning tooth one for a ratchet or an escapement. Stands on z = 0.
float sdf(vec3 p)
{
   float r = length(p.xy);
   float angle = atan(p.y, p.x);
   float n = max(floor(teeth + 0.5), 3.0);
   float pitch = 6.28318530718 / n;
   float root = radius - tooth_depth;

   // teeth: a wedge from the root to a blunt tip, its middle line leaning with the radius
   float climb = clamp((r - root) / max(tooth_depth, 1e-4), -0.5, 1.2);
   float a = angle - lean * pitch * climb;
   a = a - pitch * floor(a / pitch + 0.5);
   float half_width = 0.5 * pitch * r * mix(0.62, 0.16, clamp(climb, 0.0, 1.0));
   float slope = 0.23 * pitch * radius / max(tooth_depth, 1e-4) + abs(lean) * pitch * radius / max(tooth_depth, 1e-4);
   float tooth = max((abs(a) * r - half_width) / sqrt(1.0 + slope * slope), r - radius);
   float outer = min(r - root, tooth);

   float d = outer;
   if (spokes > 0.5)
   {
      float sector = 6.28318530718 / floor(spokes + 0.5);
      float s = angle - sector * floor(angle / sector + 0.5);
      float spoke = max(abs(r * sin(s)) - 0.5 * spoke_width * mix(1.35, 0.85, clamp(r / root, 0.0, 1.0)), -r * cos(s));
      float ring = root - rim - r;
      float fillet = 1.4 * spoke_width;
      float h = max(fillet - abs(ring - spoke), 0.0) / fillet;
      float body = min(ring, spoke) - 0.25 * fillet * h * h;
      h = max(fillet - abs(body - (r - hub)), 0.0) / fillet;
      body = min(body, r - hub) - 0.25 * fillet * h * h;
      d = max(outer, body);
   }
   vec2 w = vec2(d, abs(p.z - 0.5 * thickness) - 0.5 * thickness);
   float solid = min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
   return 0.95 * max(solid, 0.70710678 * (w.x + w.y + bevel));
}
