// @node extrude
// @name Extrude
// @category 2D to 3D
// @icon extrude
// @param height float length 20 min=0 label="Height"
// @param rounding float length 0 min=0 label="Cap rounding"
// @param taper float scalar 0 min=0 max=0.95 label="Top shrink"
// @param centred bool scalar 0 label="Centred"
// The profile grows from its plane (z = 0) up to the height, or, Centred, half the height to each side.
float lift(vec3 p)
{
   float h = 0.5 * height;
   p.z += (centred != 0) ? h : 0.0;
   float r = min(rounding, h);
   // profile scale: 1 at the bottom, 1 - taper at the top
   float s = 1.0 - taper * clamp(p.z / max(height, 1e-5), 0.0, 1.0);
   vec2 q = p.xy / s;
   float d = s * profile(q);
   // Scaling with z tilts the gradient: |d/dz| <= taper / height * (|profile| + |q|), so divide
   // by that gradient length to keep the distance a lower bound.
   float k = taper / max(height, 1e-5) * (abs(d) / s + length(q));
   d = (d + r) / sqrt(1.0 + k * k);
   // iq's opExtrusion on the profile inset by the rounding, grown back by the rounding
   vec2 w = vec2(d, abs(p.z - h) - (h - r));
   return min(max(w.x, w.y), 0.0) + length(max(w, 0.0)) - r;
}
