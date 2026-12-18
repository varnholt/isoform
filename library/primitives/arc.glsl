// @node arc
// @name Arc
// @category More Shapes
// @param radius1 float length 10 min=0 label="Radius 1"
// @param radius2 float length 3 min=0 label="Radius 2"
// @param angle float angle 180 min=1 max=360 label="Angle"
// @create radius(radius1) ring(radius2)
float sdf(vec3 p)
{
   // part of a torus with rounded ends: Radius 1 runs from the centre to the middle of the ring, Radius 2 is the
   // ring's own radius (as Torus). The arc lies flat around the pivot, spanning Angle evenly on both sides of +Y.
   // Exact (iq's capped torus).
   float half_angle = 0.5 * clamp(angle, 0.0, 6.2831853);
   vec2 direction = vec2(sin(half_angle), cos(half_angle));
   p.x = abs(p.x);
   float k = (direction.y * p.x > direction.x * p.y) ? dot(p.xy, direction) : length(p.xy);
   return sqrt(max(dot(p, p) + radius1 * radius1 - 2.0 * radius1 * k, 0.0)) - radius2;
}
