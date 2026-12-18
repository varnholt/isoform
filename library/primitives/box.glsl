// @node box
// @name Box
// @category Standard Primitives
// @order 10
// @param box_length float length 20 min=0 label="Length"
// @param width float length 20 min=0 label="Width"
// @param height float length 20 min=0 label="Height"
// @create base(width, box_length) height(height)
float sdf(vec3 p)
{
   // pivot at the centre of the base, as in 3ds Max; width along X, length along Y
   vec3 q = abs(p - vec3(0.0, 0.0, 0.5 * height)) - 0.5 * vec3(width, box_length, height);
   return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0);
}
