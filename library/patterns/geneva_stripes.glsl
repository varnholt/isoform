// @node geneva_stripes
// @name Geneva Stripes
// @category Patterns
// @order 30
// @param width float length 14 min=0.1 label="Stripe width"
// @param grain float length 0.5 min=0.01 label="Grain"
// @param angle float angle 0 label="Direction"
// The decoration of fine watch bridges: side by side stripes, each brushed in shallow arcs, so they catch the light in
// turn. Lies on faces that look up; Direction turns it.
float pattern(SurfaceInfo info)
{
   vec2 p = vec2(cos(angle) * info.local.x + sin(angle) * info.local.y, cos(angle) * info.local.y - sin(angle) * info.local.x);
   float row = floor(p.y / width);
   float across = p.y / width - row;
   // the tool leaves arcs, tilted a little towards one side of the stripe
   float arc = p.x + 0.55 * width * across * across;
   float grooves = noise(vec3(arc / grain, row * 17.0 + 0.5, across * 0.7));
   return clamp(0.86 * across * across + 0.14 * grooves * (grain / width) * 6.0, 0.0, 1.0);
}
