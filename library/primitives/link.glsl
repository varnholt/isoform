// @node link
// @name Chain Link
// @category More Shapes
// @create radius(radius) ring(thickness)
// @param straight float length 10 min=0 label="Straight length"
// @param radius float length 6 min=0 label="Bend radius"
// @param thickness float length 2 min=0
float sdf(vec3 p)
{
   vec3 q = vec3(p.x, max(abs(p.y) - 0.5 * straight, 0.0), p.z);
   return length(vec2(length(q.xy) - radius, q.z)) - thickness;
}
