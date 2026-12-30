// for modifiers that repeat a shape or a group's members at places of their own (Scatter Field)
struct CopyPlace
{
   vec3 point;  // the point in the original's space
   float size;  // of the copy, 1 as large as the original; 0: nothing to look at
   float pick;  // 0..1, which of a group's members it is
   vec2 tint;   // how much brighter (share) and how far round the colour circle (radians)
};

vec2 copy_tint = vec2(0.0);  // of the copy evaluated now

vec3 tintedColor(vec3 color, vec2 tint)
{
   // turned about the grey axis, which keeps the brightness
   const vec3 grey = vec3(0.57735027);
   float c = cos(tint.y);
   vec3 turned = color * c + cross(grey, color) * sin(tint.y) + grey * dot(grey, color) * (1.0 - c);
   return max(turned * (1.0 + tint.x), 0.0);
}

// the measured ground of a field (HeightGrid): columns, rows, first point, spacing, lowest, highest, steepness, heights
// by rows. Without columns it is the plane z = 0.
vec2 groundRange(int g)
{
   return (SOURCE[g] < 0.5) ? vec2(0.0) : vec2(SOURCE[g + 6], SOURCE[g + 7]);
}

// the sine of the steepest slope
float groundSteepness(int g)
{
   return (SOURCE[g] < 0.5) ? 0.0 : SOURCE[g + 8];
}

float groundHeight(int g, vec2 at, out vec3 up)
{
   up = vec3(0.0, 0.0, 1.0);
   int columns = int(SOURCE[g] + 0.5);
   if (columns == 0)
   {
      return 0.0;
   }
   vec2 last = vec2(columns - 1, int(SOURCE[g + 1] + 0.5) - 1);
   vec2 spacing = vec2(SOURCE[g + 4], SOURCE[g + 5]);
   vec2 q = (at - vec2(SOURCE[g + 2], SOURCE[g + 3])) / spacing;
   if (any(lessThan(q, vec2(0.0))) || any(greaterThan(q, last)))
   {
      return -1.0e9;
   }
   vec2 corner = min(floor(q), last - 1.0);
   vec2 f = q - corner;
   int k = g + 9 + int(corner.x) + int(corner.y) * columns;
   vec4 h = vec4(SOURCE[k], SOURCE[k + 1], SOURCE[k + columns], SOURCE[k + columns + 1]);
   if (min(min(h.x, h.y), min(h.z, h.w)) < -1.0e8)
   {
      return -1.0e9;
   }
   vec2 rows = mix(h.xy, h.zw, f.y);
   up = normalize(vec3(-(rows.y - rows.x) / spacing.x, -(mix(h.z, h.w, f.x) - mix(h.x, h.y, f.x)) / spacing.y, 1.0));
   return mix(rows.x, rows.y, f.x);
}
