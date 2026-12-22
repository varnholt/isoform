layout(std430, binding = 2) readonly buffer Mesh { vec4 vertices[]; };
layout(location = 0) uniform mat4 u_view_projection;
out vec3 world;
noperspective out vec3 bary;
flat out float triangle;

void main()
{
   vec4 vertex = vertices[gl_VertexID];
   world = vertex.xyz;
   triangle = vertex.w;
   bary = vec3(0.0);
   bary[gl_VertexID % 3] = 1.0;
   gl_Position = u_view_projection * vec4(world, 1.0);
}
