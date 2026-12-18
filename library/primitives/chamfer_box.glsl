// @node chamfer_box
// @name ChamferBox
// @category Extended Primitives
// @order 120
// @param box_length float length 20 min=0 label="Length"
// @param width float length 20 min=0 label="Width"
// @param height float length 20 min=0 label="Height"
// @param fillet float length 2 min=0 label="Fillet"
// @create base(width, box_length) height(height) length(fillet)
float sdf(vec3 p)
{
   // iq's rounded box, pivot at the centre of the base
   vec3 size = vec3(width, box_length, height);
   float r = min(fillet, 0.5 * min(size.x, min(size.y, size.z)));
   vec3 q = abs(p - vec3(0.0, 0.0, 0.5 * height)) - 0.5 * size + r;
   return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0) - r;
}
