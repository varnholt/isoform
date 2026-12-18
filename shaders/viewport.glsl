// Editor viewport: raymarches the scene, draws the ground grid on Z = 0 and writes the pick target.
// Comes after the generated scene code and shading.glsl. World units are millimetres, Z is up.

layout(location = 0) out vec4 out_color;
layout(location = 1) out vec4 out_pick;  // x: object id (-1 for none), y: distance along the ray in millimetres (-1 for none)

uniform mat4 u_inverse_view_projection;
uniform vec2 u_resolution;
uniform int u_show_grid;
uniform float u_grid_spacing;
uniform int u_selected_id;
uniform int u_hovered_id;
uniform int u_draft;  // 1: quick shading while modelling (see shadeDraft)

const float NO_HIT = -1.0;

const vec3 SELECTION_TINT = vec3(1.0, 0.55, 0.12);
const float SELECTION_TINT_AMOUNT = 0.35;
const float HOVER_BRIGHTEN = 0.12;

const float GRID_MAJOR_EVERY = 10.0;
const vec3 GRID_MINOR_COLOR = vec3(0.55, 0.57, 0.62);
const vec3 GRID_MAJOR_COLOR = vec3(0.68, 0.7, 0.75);
const float GRID_MINOR_OPACITY = 0.22;
const float GRID_MAJOR_OPACITY = 0.6;
const vec3 AXIS_X_COLOR = vec3(0.86, 0.26, 0.26);
const vec3 AXIS_Y_COLOR = vec3(0.4, 0.78, 0.3);
const float AXIS_OPACITY = 0.9;
const float AXIS_WIDTH_PIXELS = 1.5;

// lines closer together than this many pixels per cell melt into a flat tint, so they fade out before that
const float GRID_DENSITY_FADE_START = 0.12;
const float GRID_DENSITY_FADE_END = 0.4;

// distance fade: the grid ends this many major cells away, or this many camera heights, whichever is further
const float GRID_FADE_MAJOR_CELLS = 40.0;
const float GRID_FADE_CAMERA_HEIGHTS = 25.0;
const float GRID_FADE_START_FRACTION = 0.4;

// Quick shading while modelling: key, fill and sky light from the normal, with no shadows, no ambient occlusion and
// glass drawn as one flat tinted layer, so a pixel costs only its march, its normal and its surface
vec3 shadeDraft(vec3 rd, vec3 n, Surface s)
{
   vec3 h = normalize(LIGHT_KEY_DIRECTION - rd);
   float shininess = mix(256.0, 4.0, s.roughness);
   float specular = pow(max(dot(n, h), 0.0), shininess) * (shininess + 8.0) / 25.0;
   vec3 specular_color = mix(vec3(0.04), s.color, s.metallic);
   vec3 diffuse_color = s.color * (1.0 - s.metallic);

   vec3 light = max(dot(n, LIGHT_KEY_DIRECTION), 0.0) * vec3(1.0, 0.96, 0.9) * 1.3;
   light += max(dot(n, LIGHT_FILL_DIRECTION), 0.0) * vec3(0.55, 0.62, 0.75) * 0.35;
   light += (0.5 + 0.5 * n.z) * vec3(0.32, 0.36, 0.42);
   vec3 color = diffuse_color * light + specular_color * specular * 1.3;
   color += specular_color * background(reflect(rd, n)) * (1.0 - s.roughness) * 0.6;
   color = mix(color, s.color * background(rd), s.transmission * 0.7);
   return color + s.emission;
}

// returns line coverage (0..1) of a grid with the given spacing at a ground point, about one pixel wide
float gridLines(vec2 ground, float spacing)
{
   vec2 cell = ground / spacing;
   vec2 cell_per_pixel = max(fwidth(cell), vec2(1e-6));
   vec2 pixels_to_line = abs(fract(cell - 0.5) - 0.5) / cell_per_pixel;
   float line = 1.0 - min(min(pixels_to_line.x, pixels_to_line.y), 1.0);
   float density_fade = 1.0 - smoothstep(GRID_DENSITY_FADE_START, GRID_DENSITY_FADE_END, max(cell_per_pixel.x, cell_per_pixel.y));
   return line * density_fade;
}

// returns the coverage of an axis line where the given ground coordinate is zero
float axisLine(float coordinate)
{
   float pixels_to_line = abs(coordinate) / max(fwidth(coordinate), 1e-6);
   return 1.0 - clamp(pixels_to_line - 0.5 * AXIS_WIDTH_PIXELS, 0.0, 1.0);
}

// how much of each grid layer covers a pixel, already faded with distance
struct GridCoverage
{
   float minor;
   float major;
   float axis_x;
   float axis_y;
};

// ground is the hit point of the ray on Z = 0; must run in uniform control flow because it uses derivatives
GridCoverage gridCoverage(vec2 ground, float ground_distance, float camera_height)
{
   float fade_end = max(u_grid_spacing * GRID_MAJOR_EVERY * GRID_FADE_MAJOR_CELLS, camera_height * GRID_FADE_CAMERA_HEIGHTS);
   float fade = 1.0 - smoothstep(fade_end * GRID_FADE_START_FRACTION, fade_end, ground_distance);

   GridCoverage coverage;
   coverage.minor = gridLines(ground, u_grid_spacing) * GRID_MINOR_OPACITY * fade;
   coverage.major = gridLines(ground, u_grid_spacing * GRID_MAJOR_EVERY) * GRID_MAJOR_OPACITY * fade;
   coverage.axis_x = axisLine(ground.y) * AXIS_OPACITY * fade;
   coverage.axis_y = axisLine(ground.x) * AXIS_OPACITY * fade;
   return coverage;
}

// blends the grid over a display colour
vec3 drawGrid(vec3 color, GridCoverage coverage)
{
   color = mix(color, GRID_MINOR_COLOR, coverage.minor);
   color = mix(color, GRID_MAJOR_COLOR, coverage.major);
   color = mix(color, AXIS_X_COLOR, coverage.axis_x);
   color = mix(color, AXIS_Y_COLOR, coverage.axis_y);
   return color;
}

void main()
{
   // the ray runs from the near plane to the far plane through this pixel; works for perspective and orthographic
   vec2 ndc = gl_FragCoord.xy / u_resolution * 2.0 - 1.0;
   vec4 near_point = u_inverse_view_projection * vec4(ndc, -1.0, 1.0);
   vec4 far_point = u_inverse_view_projection * vec4(ndc, 1.0, 1.0);
   vec3 ro = near_point.xyz / near_point.w;
   vec3 ray = far_point.xyz / far_point.w - ro;
   float t_max = length(ray);
   vec3 rd = ray / t_max;

   // the ground hit is computed for every pixel, outside any branch, so the grid's screen derivatives stay valid
   float t_ground = (abs(rd.z) > 1e-9) ? (-ro.z / rd.z) : NO_HIT;
   vec2 ground = ro.xy + rd.xy * max(t_ground, 0.0);
   bool grid_visible = (u_show_grid != 0) && (t_ground > 0.0) && (t_ground < t_max);
   GridCoverage grid = gridCoverage(ground, t_ground, abs(ro.z));

   float t = raymarch(ro, rd, 0.0, t_max);
   vec3 color;
   float object_id = NO_HIT;
   if (t > 0.0)
   {
      vec3 p = ro + rd * t;
      vec3 n = sceneNormal(p, t);
      surface_normal = n;
      Surface surface = mapSurface(p);
      object_id = surface.object_id;
      int id = int(round(object_id));
      if (id == u_selected_id)
      {
         surface.color = mix(surface.color, SELECTION_TINT, SELECTION_TINT_AMOUNT);
      }
      vec3 behind = vec3(0.0);
      vec3 lit;
      if (u_draft != 0)
      {
         lit = shadeDraft(rd, n, surface);
      }
      else
      {
         lit = shadeHit(ro, rd, t, t_max, n, surface, behind);
      }
      color = toDisplay(lit + behind * background(rd));
      if ((id == u_hovered_id) && (id != u_selected_id))
      {
         color = mix(color, vec3(1.0), HOVER_BRIGHTEN);
      }
   }
   else
   {
      color = toDisplay(background(rd));
   }

   // the grid shows where the ground is nearer than the model, so the model hides it and it shows through below Z = 0
   if (grid_visible && ((t < 0.0) || (t_ground < t)))
   {
      color = drawGrid(color, grid);
   }

   out_color = vec4(color, 1.0);
   out_pick = vec4(object_id, t, 0.0, 0.0);
}
