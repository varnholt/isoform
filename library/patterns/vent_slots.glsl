// @node vent_slots
// @name Vent Slots
// @category Patterns
// @tags ventilation, louver, cooling, grille, air intake, slits
// @order 80
// @relief strength=-1.5 detail=0.4
// @param slot_length float length 15 min=0.5 max=300 label="Slot length"
// @param width float length 2.2 min=0.1 max=100 label="Slot width"
// @param spacing float length 5 min=0.2 max=200 label="Spacing"
// @param gap float length 5 min=0.1 max=200 label="Gap at the ends"
// @param edge float length 0.4 min=0.05 max=10 step=0.05 label="Edge width"
// @param wrap float count 0 choices=Top|Front|Side|Round label="Laid out"
// @param radius float length 10 min=0.1 max=1000 label="Radius (round)"

// Rows of slots with round ends; deeper than the plate they let the air through.

float pattern(SurfaceInfo info)
{
   vec2 period = vec2(slot_length + gap, spacing);
   vec3 q = reliefLayout(info.local, wrap, radius, period.x);
   vec2 p = abs(q.xy - period * (floor(q.xy / period) + 0.5));
   float d = length(vec2(max(p.x - 0.5 * (slot_length - width), 0.0), p.y)) - 0.5 * width;
   return q.z * clamp(0.5 - d / edge, 0.0, 1.0);
}
