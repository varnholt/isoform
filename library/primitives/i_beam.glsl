// @node i_beam
// @name I-Beam
// @category Structure
// @tags girder, steel beam, H-beam, IPE, joist, construction, truss
// @order 2780
// @param height float length 100 min=2 max=1200 label="Height"
// @param width float length 55 min=2 max=600 label="Width"
// @param web float length 4.1 min=0.2 max=100 label="Web thickness"
// @param flange float length 5.7 min=0.2 max=100 label="Flange thickness"
// @param root float length 7 min=0 max=100 label="Root radius"
// @param beam_length float length 200 min=1 max=10000 label="Length"
float sdf(vec3 p)
{
   // stands on z = 0; the flanges face along y. The sizes to start with are those of an IPE 100
   vec2 half_size = 0.5 * vec2(width, height);
   float w = 0.5 * min(web, 0.8 * half_size.x);
   float inner = half_size.y - min(flange, 0.6 * half_size.y);
   float r = clamp(root, 0.1 * w, 0.8 * min(half_size.x - w, inner));
   vec2 q = abs(vec2(p.x, p.y));
   // the space beside the web, with rounded corners
   vec2 c = vec2(w - q.x, q.y - inner) + r;
   float space = min(max(c.x, c.y), 0.0) + length(max(c, 0.0)) - r;
   float d = max(machineRectangle(q, half_size, 0.0), -space);
   return metricIntersect(d, abs(p.z - 0.5 * beam_length) - 0.5 * beam_length);
}
