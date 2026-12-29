// @node heat_sink
// @name Heat Sink
// @category Electrics
// @tags cooler, fins, radiator, cooling, thermal, processor, pin fin, aluminium
// @order 2700
// @param width float length 40 min=4 max=500 label="Width"
// @param depth float length 40 min=4 max=1000 label="Depth"
// @param height float length 20 min=1 max=300 label="Height"
// @param base float length 4 min=0.3 max=50 label="Base"
// @param fins float count 9 min=2 max=60 label="Fins"
// @param fin_width float length 1.4 min=0.1 max=30 label="Fin thickness"
// @param cuts float count 0 min=0 max=40 label="Cross cuts"
float sdf(vec3 p)
{
   // stands on z = 0, the fins run along y; cross cuts turn them into pins
   float ground = min(base, 0.8 * height);
   float count = floor(fins + 0.5);
   float blocks = floor(cuts + 0.5) + 1.0;
   float fin = min(fin_width, 0.7 * width / count);
   float pitch = (width - fin) / (count - 1.0);
   float gap = blocks > 1.5 ? min(pitch - fin, 0.5 * depth / blocks) : 0.0;
   float block = (depth - gap * (blocks - 1.0)) / blocks;
   float d = machineBox(p - vec3(0.0, 0.0, 0.5 * ground), 0.5 * vec3(width, depth, ground));
   vec3 q = vec3(machineRow(p.x, count, pitch), machineRow(p.y, blocks, block + gap), p.z - 0.5 * height);
   return min(d, machineBox(q, 0.5 * vec3(fin, block, height)));
}
