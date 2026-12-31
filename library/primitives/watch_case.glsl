// @node watch_case
// @name Watch Case
// @category Mechanical
// @retired
// @order 1067
// @create radius(radius)
// @param radius float length 200 min=10 label="Radius"
// @param height float length 88 min=2 label="Height"
// @param opening float length 174 min=5 label="Opening radius"
// @param depth float length 26 min=0 label="Opening depth"
// @param strap float length 204 min=1 label="Strap width"
// @param lug_length float length 45 min=0 label="Lug length"
// A round wristwatch case with a stepped bezel, an opening for the dial and four lugs that curve down to the strap, which
// runs along Y. The Part mask gives each part its own material: 1 middle and lugs, 2 bezel and bevels. Stands on z = 0.
float sdf(vec3 p)
{
   float r = length(p.xy);
   float waist = 0.66 * height;
   // middle: slightly barrel shaped
   vec2 w = vec2(r - radius + 0.00035 * (p.z - 0.4 * height) * (p.z - 0.4 * height) * 88.0 / height, abs(p.z - 0.5 * waist) - 0.5 * waist);
   float middle = min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
   float cut = 0.7071 * (w.x + w.y + 0.03 * radius);
   float metal = max(middle, cut);

   // lugs: arched bars on both sides of the strap
   float bar = 0.135 * radius;
   vec2 side = vec2(abs(p.x) - 0.5 * strap - 0.5 * bar, abs(p.y));
   float reach = radius + lug_length;
   float arch = 3.6 * radius;
   float crown = length(vec2(side.y, p.z - waist + arch + 0.02 * radius)) - arch;
   float belly = 0.42 * waist - p.z - 0.55 * max(side.y - 0.8 * radius, 0.0);
   vec2 l = vec2(abs(side.x) - 0.5 * bar, max(max(crown, 0.8 * belly), side.y - reach));
   float lug = max(l.x, l.y);
   float lug_cut = 0.7071 * (l.x + max(crown, side.y - reach) + 0.026 * radius);
   lug = max(max(lug, lug_cut), 0.72 * radius - side.y);
   float body = min(metal, lug);
   bool polished = (metal < lug) ? (cut > middle - 0.001 * radius) : (lug_cut > max(l.x, l.y) - 0.001 * radius);

   // bezel: a ring that steps in and slopes towards the glass
   float outer = 0.965 * radius;
   vec2 b = vec2(r - outer, abs(p.z - 0.5 * (waist + height)) - 0.5 * (height - waist));
   float ring = min(max(b.x, b.y), 0.0) + length(max(b, 0.0));
   ring = max(ring, 0.55 * (r - outer) + 0.835 * (p.z - height + 0.10 * radius * 0.6));
   float d = min(body, ring);
   surface_part = ((ring < body) || polished) ? 2.0 : 1.0;

   float hole = max(r - opening, height - depth - p.z);
   if (-hole > d)
   {
      surface_part = 2.0;
   }
   return 0.8 * max(d, -hole);
}
