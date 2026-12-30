const int SURFACE_SLOTS = 8;
bool surface_tracking = false;
int surface_slot_count = 0;
int surface_slot_id[SURFACE_SLOTS];
int surface_slot_look[SURFACE_SLOTS];
int surface_slot_look_base[SURFACE_SLOTS];
float surface_slot_weight[SURFACE_SLOTS];
vec3 surface_slot_point[SURFACE_SLOTS];
float surface_slot_shape[SURFACE_SLOTS];
float surface_slot_part[SURFACE_SLOTS];
float surface_id = -1.0;  // the pick id of what was evaluated last

// Heaped ground (see heapedground.glsl) measures shapes without their Surface Noise, and needs to know how much shorter
// than the height above the surface the safe distance of a noisy ground is.
bool smooth_shapes = false;
bool heap_collecting = false;  // the group evaluated next adds its members' heaps instead of returning a distance
float distance_shortening = 1.0;
float ground_shortening = 1.0;

void trackShape(int id, int look, int look_base, vec3 q, float shape_d)
{
   surface_id = float(id);
   // more shapes than slots at one point is not expected; the last one is overwritten
   int i = min(surface_slot_count, SURFACE_SLOTS - 1);
   surface_slot_id[i] = id;
   surface_slot_look[i] = look;
   surface_slot_look_base[i] = look_base;
   surface_slot_weight[i] = 1.0;
   surface_slot_point[i] = q;
   surface_slot_shape[i] = shape_d;
   surface_slot_part[i] = surface_part;
   surface_part = 0.0;
   surface_slot_count = i + 1;
}

// modifiers moved the surface of what was recorded from first on to distance d: upper material layers show near either one
void trackMovedSurface(int first, float d)
{
   for (int i = max(first, 0); i < surface_slot_count; i++)
   {
      surface_slot_shape[i] = min(abs(surface_slot_shape[i]), abs(d));
   }
}

// folds a member (records from start on, distance b) into what came before it (records from first on, distance a):
// the member's look shows by weight w; the id follows the closer surface, so clicking a cut face selects the cutter
float trackMember(int first, int start, float a, float b, float w, float id_a)
{
   float id = (abs(b) < abs(a)) ? surface_id : id_a;
   int n = first;
   for (int i = first; i < surface_slot_count; i++)
   {
      float weight = surface_slot_weight[i] * ((i < start) ? (1.0 - w) : w);
      if (weight > 0.0)
      {
         surface_slot_id[n] = surface_slot_id[i];
         surface_slot_look[n] = surface_slot_look[i];
         surface_slot_look_base[n] = surface_slot_look_base[i];
         surface_slot_weight[n] = weight;
         surface_slot_point[n] = surface_slot_point[i];
         surface_slot_shape[n] = surface_slot_shape[i];
         surface_slot_part[n] = surface_slot_part[i];
         n++;
      }
   }
   surface_slot_count = n;
   return id;
}

#ifdef SHADERTOY_EXPORT
struct SurfaceRecords
{
   int count;
};

SurfaceRecords recordsSoFar()
{
   return SurfaceRecords(surface_slot_count);
}

void dropRecordsAfter(SurfaceRecords before)
{
   surface_slot_count = before.count;
}

void moveSlot(int from, int to)
{
   surface_slot_id[to] = surface_slot_id[from];
   surface_slot_look[to] = surface_slot_look[from];
   surface_slot_look_base[to] = surface_slot_look_base[from];
   surface_slot_weight[to] = surface_slot_weight[from];
   surface_slot_point[to] = surface_slot_point[from];
   surface_slot_shape[to] = surface_slot_shape[from];
   surface_slot_part[to] = surface_slot_part[from];
}

// the same for a sharply added member with one record: only the nearer of the two shows. It needs no loop, which makes
// scenes of many parts build much faster.
float trackNearer(int first, SurfaceRecords before, float a, float b, float id_a)
{
   bool nearer = b < a;
   if (nearer)
   {
      moveSlot(before.count, first);
   }
   surface_slot_count = nearer ? (first + 1) : before.count;
   return (abs(b) < abs(a)) ? surface_id : id_a;
}
#endif
