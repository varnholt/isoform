// @node slotted_screw
// @name Slotted Screw
// @category Mechanical
// @order 1063
// @create radius(radius)
// @param radius float length 7 min=0.2 label="Head radius"
// @param height float length 5 min=0.1 label="Head height"
// @param slot float length 1.6 min=0.05 label="Slot width"
// @param bevel float length 0.8 min=0 label="Bevel"
// The head of a watch screw: flat, with a bevelled rim and a slot. Stands on z = 0.
float sdf(vec3 p)
{
   vec2 w = vec2(length(p.xy) - radius, abs(p.z - 0.5 * height) - 0.5 * height);
   float d = min(max(w.x, w.y), 0.0) + length(max(w, 0.0));
   d = max(d, 0.70710678 * (w.x + ((p.z > 0.5 * height) ? w.y : -height) + bevel));
   vec2 cut = vec2(abs(p.y) - 0.5 * slot, 0.55 * height - p.z);
   d = max(d, -max(cut.x, cut.y));
   return max(d, -0.70710678 * (cut.x + height - p.z - 0.25 * bevel));
}
