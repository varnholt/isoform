// Editor viewport, second pass: scales the raymarched image to the viewport size and draws the selection outline.
// The outline needs the object ids of neighbouring pixels, which the raymarching pass does not have.
// Needs a #version line in front.

layout(binding = 0) uniform sampler2D u_scene_color;
layout(binding = 1) uniform sampler2D u_scene_pick;  // x: object id, -1 for none

uniform vec2 u_output_size;
uniform int u_selected_id;

layout(location = 0) out vec4 out_color;

const vec3 OUTLINE_COLOR = vec3(1.0, 0.62, 0.15);
const int OUTLINE_RADIUS_PIXELS = 2;
// a few selected neighbours already give a solid line; the ramp only softens the outline's outer edge
const float OUTLINE_SOLID_FRACTION = 0.33;

int objectAt(vec2 output_pixel)
{
   ivec2 pick_size = textureSize(u_scene_pick, 0);
   ivec2 texel = clamp(ivec2(output_pixel / u_output_size * vec2(pick_size)), ivec2(0), pick_size - 1);
   return int(round(texelFetch(u_scene_pick, texel, 0).x));
}

void main()
{
   vec3 color = texture(u_scene_color, gl_FragCoord.xy / u_output_size).rgb;

   // an outline pixel is not part of the selected object but has a selected neighbour within the radius
   if ((u_selected_id >= 0) && (objectAt(gl_FragCoord.xy) != u_selected_id))
   {
      int selected_neighbours = 0;
      int neighbours = 0;
      for (int y = -OUTLINE_RADIUS_PIXELS; y <= OUTLINE_RADIUS_PIXELS; y++)
      {
         for (int x = -OUTLINE_RADIUS_PIXELS; x <= OUTLINE_RADIUS_PIXELS; x++)
         {
            if (x * x + y * y > OUTLINE_RADIUS_PIXELS * OUTLINE_RADIUS_PIXELS)
            {
               continue;
            }
            neighbours++;
            if (objectAt(gl_FragCoord.xy + vec2(x, y)) == u_selected_id)
            {
               selected_neighbours++;
            }
         }
      }
      float coverage = clamp(float(selected_neighbours) / (float(neighbours) * OUTLINE_SOLID_FRACTION), 0.0, 1.0);
      color = mix(color, OUTLINE_COLOR, coverage);
   }

   out_color = vec4(color, 1.0);
}
