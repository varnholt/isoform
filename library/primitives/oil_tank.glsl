// @node oil_tank
// @name OilTank
// @category Extended Primitives
// @order 140
// @param radius float length 10 min=0.001 label="Radius"
// @param height float length 30 min=0 label="Height"
// @param cap_height float length 4 min=0.001 label="Cap Height"
// @create radius(radius) height(height) length(cap_height)
// iq's cut sphere: a ball of radius r cut by the plane z = h, keeping the part above it
float oil_tank_cap(vec3 p, float r, float h)
{
   float w = sqrt(max(r * r - h * h, 0.0));
   vec2 q = vec2(length(p.xy), p.z);
   float s = max((h - r) * q.x * q.x + w * w * (h + r - 2.0 * q.y), h * q.x - w * q.y);
   return (s < 0.0) ? (length(q) - r) : ((q.x < w) ? (h - q.y) : length(q - vec2(w, h)));
}

float sdf(vec3 p)
{
   // a cylinder with a domed cap at each end; the height is overall, pivot at the centre of the base
   float c = clamp(cap_height, 0.001, min(radius, 0.5 * height));
   // the dome is a slice of a ball that meets the cylinder wall at the cap's foot
   float ball = (radius * radius + c * c) / (2.0 * c);
   float top = oil_tank_cap(p - vec3(0.0, 0.0, height - ball), ball, ball - c);
   float bottom = oil_tank_cap(vec3(p.xy, ball - p.z), ball, ball - c);
   vec2 d = vec2(length(p.xy) - radius, abs(p.z - 0.5 * height) - (0.5 * height - c));
   float body = min(max(d.x, d.y), 0.0) + length(max(d, 0.0));
   return min(body, min(top, bottom));
}
