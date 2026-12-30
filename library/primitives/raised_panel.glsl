// @node raised_panel
// @name Raised Panel
// @category Panels
// @tags plate, cover, armour, armor, greeble, boss, pad, hard surface, sci-fi
// @order 2902
// @param width float length 60 min=0.5 max=5000 label="Width"
// @param panel_length float length 40 min=0.5 max=5000 label="Length"
// @param height float length 2 min=0.05 max=1000 label="Height"
// @param corner float length 6 min=0 max=2500 label="Corner"
// @param style float count 0 choices=Rounded|Angled label="Corner shape"
// @param bevel float length 0.6 min=0 max=100 label="Bevel"
float sdf(vec3 p)
{
   // lies on z = 0
   float least = 0.5 * min(width, panel_length);
   float edge = clamp(bevel, 0.002 * least, min(0.4 * least, 0.9 * height));
   float most = 0.98 * least - (style > 0.5 ? 0.4142136 * edge : 0.0);  // leaves a straight piece on the bevel
   float side = machinePanel(vec2(p.x, p.y), 0.5 * vec2(width, panel_length), clamp(corner, 1.2 * edge, most), style);
   float d = metricIntersect(side, abs(p.z - 0.5 * height) - 0.5 * height);
   return max(d, 0.7071068 * (side + p.z - height + edge));
}
