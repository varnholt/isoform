// @node square_nut
// @name Square Nut
// @category Fasteners
// @tags four-sided, channel, slot, DIN 557, DIN 562
// @order 2105
// @param size float count 5 choices=M2|M2.5|M3|M4|M5|M6|M8|M10|M12 label="Size"
// @param threaded bool scalar 1 label="Real thread"
// @param clearance float length 0 min=0 max=0.5 step=0.05 label="Print clearance"
float sdf(vec3 p)
{
   // stands on z = 0 with its flat side; the upper side is chamfered
   float width = metricAcrossFlats(size);
   float height = metricSquareHeight(size);
   vec2 side = abs(p.xy) - 0.5 * width;
   float outline = min(max(side.x, side.y), 0.0) + length(max(side, 0.0));
   float body = metricIntersect(outline, abs(p.z - 0.5 * height) - 0.5 * height);
   body = max(body, 0.5 * (length(p.xy) - 0.475 * width) + 0.8660254 * (p.z - height));
   return max(body, -metricBore(p, size, height, threaded != 0, clearance));
}
