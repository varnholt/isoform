// @node union_heap
// @name Add, heaped ground
// @mode union
// @blend heaped
// @follows_distance
// @param heap_height float length 3 min=0 label="Heap height"
// @param heap_width float length 9 min=0 label="Heap width"

// What is there already (sand, snow, soil) rises in a soft slope around the added object, as if it had drifted there.
// Where the two touch, the ground stands heap height above its old surface; heap width away from the object it is flat
// again. The object keeps its exact shape, and each keeps its own material, unlike a smooth blend.
//
// Everything already in the group counts as ground, so an object added later also heaps up the objects before it. Put
// several stones in a group of their own and heap the ground around that group once.

// The slope falls with the square of the distance from the object, height * share^2, where share is 1 at the object and
// 0 at the end of the slope. The distance to it is the r for which a - r = height * share(b - r)^2, as going r closer
// changes both distances by r at most: a quadratic equation, and never longer than the true distance.
float unionHeapGround(float a, float b, float height, float width)
{
   float reach = max(width, 1e-4);
   float inside = max(a - b + reach, 0.0);
   float share = min(2.0 * inside / (reach + sqrt(reach * reach + 4.0 * height * inside)), 1.0);
   return a - height * share * share;
}
float combine(float a, float b)
{
   return min(b, unionHeapGround(a, b, heap_height, heap_width));
}
float weight(float a, float b)
{
   return (b < unionHeapGround(a, b, heap_height, heap_width)) ? 1.0 : 0.0;
}
