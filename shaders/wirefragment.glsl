layout(binding = 0) uniform sampler2D u_color;
layout(binding = 1) uniform sampler2D u_pick;
layout(location = 1) uniform mat4 u_inverse;
layout(location = 2) uniform vec2 u_size;
layout(location = 3) uniform float u_tolerance;
layout(location = 4) uniform int u_diagonals;
layout(location = 5) uniform float u_opacity;
layout(location = 6) uniform int u_depth_only;
in vec3 world;
noperspective in vec3 bary;
flat in float triangle;
layout(location = 0) out vec4 color;

void main()
{
   if (u_depth_only != 0)
      return;
   vec3 distance_px = bary / max(fwidth(bary), vec3(1e-6));
   float edge = min(distance_px.x, distance_px.z);
   if (triangle > 0.5 || u_diagonals != 0)
      edge = min(edge, distance_px.y);
   if (!gl_FrontFacing || edge >= 0.85)
      discard;

   // Match the near-plane ray origin used by the SDF pick pass.
   vec2 uv = gl_FragCoord.xy / u_size;
   vec2 hit = texelFetch(u_pick, ivec2(uv * textureSize(u_pick, 0)), 0).xy;
   vec4 near_point = u_inverse * vec4(uv * 2.0 - 1.0, -1.0, 1.0);
   if (hit.x < 0.0 || abs(length(world - near_point.xyz / near_point.w) - hit.y) > u_tolerance)
      discard;
   vec3 ink = triangle > 0.5 ? vec3(1.0, 0.58, 0.12) : vec3(0.04, 0.82, 0.88);
   float coverage = 1.0 - smoothstep(0.1, 0.85, edge);
   color = vec4(mix(textureLod(u_color, uv, 0.0).rgb, ink, u_opacity * coverage), 1.0);
}
