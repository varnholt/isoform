#ifdef COST_VIEW
int cost_stage = 0;  // what map() is evaluated for: 0 view ray, 1 shadow, 2 normal and occlusion, 3 glass
uint cost_calls[4] = uint[4](0u, 0u, 0u, 0u);
uint cost_parts[4] = uint[4](0u, 0u, 0u, 0u);  // parts computed, by the same kinds
bool cost_sampled = false;  // this pixel adds its parts to cost_per_part
// for object id i: [2i] how often it was computed, [2i + 1] the GPU clock ticks it took, in units of 2^COST_TIME_SHIFT
#ifndef ISOFORM_GL41
layout(std430, binding = 3) buffer CostPerPart
{
   uint cost_per_part[];
};
#endif
const int COST_TIME_SHIFT = 6;
#endif

