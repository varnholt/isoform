// @node light_panel
// @name Light Panel
// @category Lighting
// @order 1090
// @create base(width, depth)
// @param width float length 100 min=1 label="Width"
// @param depth float length 100 min=1 label="Depth"
// @param thickness float length 2 min=0.1 label="Thickness"
// A photographer's soft box: a flat panel that shines along -Z when it has a Glow material (more strength, more light).
// Path traced pictures aim for its face directly, so its soft light and shadows are clean after few passes.
vec3 lamp(vec3 p, vec4 random, out vec3 normal, out float area)
{
   normal = vec3(0.0, 0.0, -1.0);
   area = (p.z < 0.0) ? (width * depth) : 0.0;
   return vec3((random.xy - 0.5) * vec2(width, depth), 0.0);
}

float lampArea(vec3 p, vec3 point)
{
   return ((p.z < 0.0) && (point.z < 0.5 * thickness)) ? (width * depth) : 0.0;
}

float sdf(vec3 p)
{
   vec3 d = abs(p - vec3(0.0, 0.0, 0.5 * thickness)) - 0.5 * vec3(width, depth, thickness);
   return length(max(d, 0.0)) + min(max(d.x, max(d.y, d.z)), 0.0);
}
