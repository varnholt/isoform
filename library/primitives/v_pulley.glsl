// @node v_pulley
// @name V-Belt Pulley
// @category Turning
// @tags sheave, wheel, belt drive, groove, motor, DIN 2211
// @retired
// @order 2420
// @param diameter float length 60 min=10 max=1000 label="Diameter"
// @param groove_width float length 10 min=1 max=60 label="Groove width"
// @param bore_diameter float length 10 min=0.5 max=300 label="Bore"
// @param hub_diameter float length 22 min=1 max=500 label="Hub diameter"
// @param hub_height float length 20 min=1 max=300 label="Hub height"
float sdf(vec3 p)
{
   // stands on z = 0 with the longer end of the hub up; the walls of the groove enclose 38 degrees
   float outer = 0.5 * diameter;
   float bore = min(0.5 * bore_diameter, 0.4 * outer);
   float hub = clamp(0.5 * hub_diameter, 1.15 * bore, 0.6 * outer);
   float width = 1.5 * groove_width;
   float height = max(hub_height, width);
   float depth = min(1.05 * groove_width, 0.25 * outer);
   float floor_half = 0.5 * groove_width - 0.3443276 * depth;
   float rim = outer - depth - 0.22 * groove_width;  // the inside of the rim
   float web = 0.18 * width;  // how far the disc lies below the faces
   float edge = 0.06 * groove_width;
   float mid = 0.5 * width;
   float slope = max(min(0.5 * web, 0.2 * (rim - hub)), 0.0);
   vec2 q = vec2(length(p.xy), p.z);
   vec4 s = machineFrom(q, vec2(bore + edge, 0.0));
   if (rim > hub + 0.3 * groove_width)
   {
      s = machineTo(s, q, vec2(hub - edge, 0.0));
      s = machineTo(s, q, vec2(hub, edge));
      s = machineTo(s, q, vec2(hub, web));
      s = machineTo(s, q, vec2(rim - slope, web));
      s = machineTo(s, q, vec2(rim, 0.0));
   }
   s = machineTo(s, q, vec2(outer - edge, 0.0));
   s = machineTo(s, q, vec2(outer, edge));
   s = machineTo(s, q, vec2(outer, mid - 0.5 * groove_width));
   s = machineTo(s, q, vec2(outer - depth, mid - floor_half));
   s = machineTo(s, q, vec2(outer - depth, mid + floor_half));
   s = machineTo(s, q, vec2(outer, mid + 0.5 * groove_width));
   s = machineTo(s, q, vec2(outer, width - edge));
   s = machineTo(s, q, vec2(outer - edge, width));
   if (rim > hub + 0.3 * groove_width)
   {
      s = machineTo(s, q, vec2(rim, width));
      s = machineTo(s, q, vec2(rim - slope, width - web));
      s = machineTo(s, q, vec2(hub, width - web));
   }
   else
   {
      s = machineTo(s, q, vec2(hub, width));
   }
   s = machineTo(s, q, vec2(hub, max(height - edge, width)));
   s = machineTo(s, q, vec2(hub - edge, height));
   s = machineTo(s, q, vec2(bore + edge, height));
   s = machineTo(s, q, vec2(bore, height - edge));
   s = machineTo(s, q, vec2(bore, edge));
   s = machineTo(s, q, vec2(bore + edge, 0.0));
   return machineDistance(s);
}
