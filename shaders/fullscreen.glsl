// Vertex shader for full-screen passes: one triangle that covers the whole target, no vertex buffer needed.
// Needs a #version line in front.

void main()
{
   vec2 corner = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
   gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
