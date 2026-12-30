// @node union_heap
// @name Add, heaped ground
// @mode union
// @blend heaped
// @follows_distance
// @param heap_height float length 3 min=0 label="Heap height"
// @param heap_width float length 9 min=0 label="Heap width"
// @param heap_unevenness float scalar 0.3 min=0 max=0.6 label="Unevenness"

// What is there already (sand, snow, soil) rises in a soft slope around the added object, as if it had drifted there.
// Heap height and heap width are for objects that stick out far. A heap is never higher than a quarter of how far its
// object sticks out, and gets narrower with it, so small stones get small heaps. Unevenness varies both along the edge.
// The object keeps its exact shape, and each keeps its own material, unlike a smooth blend.
//
// Everything already in the group counts as ground, so an object added later also heaps up the objects before it. Put
// several stones in a group of their own and heap the ground around that group once: every stone gets a heap of its own
// size, and heaps that meet flow into each other.

bool surround(float a, float b)
{
   return heapStart(a, b, heap_height, heap_width, heap_unevenness);
}
float combine(float a, float b)
{
   return min(b, heapedGround(a, b));
}
float weight(float a, float b)
{
   return (b < heapedGround(a, b)) ? 1.0 : 0.0;
}
