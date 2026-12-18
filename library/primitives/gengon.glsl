// @node gengon
// @name Gengon
// @category Extended Primitives
// @order 180
// @param sides float count 6 min=3 max=64 label="Sides"
// @param radius float length 10 min=0 label="Radius"
// @param fillet float length 0 min=0 label="Fillet"
// @param height float length 20 min=0 label="Height"
// @create radius(radius) height(height) length(fillet)
// iq's regular polygon with circumradius r
float gengon_polygon(vec2 p, float r, float n)
{
   float an = 3.14159265 / n;
   vec2 acs = vec2(cos(an), sin(an));
   float bn = mod(atan(p.x, p.y), 2.0 * an) - an;
   p = length(p) * vec2(cos(bn), abs(sin(bn)));
   p -= r * acs;
   p.y += clamp(-p.y, 0.0, r * acs.y);
   return length(p) * sign(p.x);
}

float sdf(vec3 p)
{
   // a regular n-sided prism with rounded side edges; radius to the corners, pivot at the centre of the base
   float n = max(floor(sides + 0.5), 3.0);
   float inradius = radius * cos(3.14159265 / n);
   float f = min(fillet, inradius);
   // inset so the flat faces stay where they were, then round by the fillet
   float d = gengon_polygon(p.xy, (inradius - f) / cos(3.14159265 / n), n) - f;
   vec2 w = vec2(d, abs(p.z - 0.5 * height) - 0.5 * height);
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
}
