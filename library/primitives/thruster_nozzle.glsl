// @node thruster_nozzle
// @name Thruster Nozzle
// @category Panels
// @tags rocket, engine, bell, exhaust, sci-fi, space, jet, booster, greeble
// @order 2940
// @param diameter float length 60 min=4 max=1000 label="Mouth diameter"
// @param height float length 64 min=4 max=1000 label="Length"
// @param throat float length 16 min=1 max=600 label="Throat diameter"
// @param bands float count 3 min=0 max=8 label="Bands"
float sdf(vec3 p)
{
   // the mounting flange stands on z = 0, the bell opens upwards
   float mouth = 0.5 * diameter;
   float neck_radius = min(0.5 * throat, 0.7 * mouth);
   float wall = 0.05 * mouth;
   float flange = max(0.6 * mouth, 1.5 * neck_radius);
   float chamber = 0.76 * flange;
   float plate = 0.05 * height;
   float neck = 0.3 * height;
   float far = 4.0 * mouth;
   vec2 q = vec2(length(p.xy), p.z);
   vec4 s = machineFrom(q, vec2(-far, 0.0));
   s = machineTo(s, q, vec2(flange, 0.0));
   s = machineTo(s, q, vec2(flange, plate));
   s = machineTo(s, q, vec2(chamber, plate));
   s = machineTo(s, q, vec2(chamber, 0.2 * height));
   for (int i = 0; i <= 16; ++i)
   {
      float t = 0.0625 * float(i);
      s = machineTo(s, q, vec2(mix(neck_radius, mouth, t * (1.7 - 0.7 * t)) + wall, mix(neck, height, t)));
   }
   for (int i = 16; i >= 0; --i)
   {
      float t = 0.0625 * float(i);
      s = machineTo(s, q, vec2(mix(neck_radius, mouth, t * (1.7 - 0.7 * t)), mix(neck, height, t)));
   }
   s = machineTo(s, q, vec2(-far, neck));
   s = machineTo(s, q, vec2(-far, 0.0));
   float d = machineDistance(s);
   float count = floor(bands + 0.5);
   for (int i = 0; i < 8; ++i)
   {
      if (float(i) >= count) break;
      float place = 16.0 * (float(i) + 1.0) / (count + 1.0);
      float low = min(floor(place), 15.0);
      float t = 0.0625 * low;
      float u = t + 0.0625;
      float r = mix(mix(neck_radius, mouth, t * (1.7 - 0.7 * t)), mix(neck_radius, mouth, u * (1.7 - 0.7 * u)), place - low);
      vec2 b = abs(q - vec2(r + 1.4 * wall, mix(neck, height, 0.0625 * place))) - vec2(0.8 * wall, 0.012 * height);
      d = min(d, metricIntersect(b.x, b.y));
   }
   return min(d, machineBolts(p, 8.0, 0.5 * (chamber + flange), 0.28 * (flange - chamber), plate));
}
