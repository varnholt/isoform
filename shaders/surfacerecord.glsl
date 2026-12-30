bool surface_tracking = false;
int surface_slot_count = 0;  // stays 0, there is no list

// The surface nearest so far: its look, where that reads its values, the point it sees, the shape's distance and its part.
// No place of this scene shows more than one look, so a single record will do, and not a list: some drivers need
// minutes for lists that are written in many places.
struct SurfaceRecords
{
   int look;
   int look_base;
   vec3 point;
   float shape;
   float part;
};
SurfaceRecords surface_record = SurfaceRecords(-1, 0, vec3(0.0), 0.0, 0.0);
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
   surface_record = SurfaceRecords(look, look_base, q, shape_d, surface_part);
   surface_part = 0.0;
}

// modifiers moved the surface of the shape to distance d: upper material layers show near either one
void trackMovedSurface(int first, float d)
{
   surface_record.shape = min(abs(surface_record.shape), abs(d));
}

SurfaceRecords recordsSoFar()
{
   return surface_record;
}

void dropRecordsAfter(SurfaceRecords before)
{
   surface_record = before;
}

// a member at distance b was added to what lies at distance a: only the nearer of the two shows
float trackNearer(int first, SurfaceRecords before, float a, float b, float id_a)
{
   if (b >= a)
   {
      surface_record = before;
   }
   return (abs(b) < abs(a)) ? surface_id : id_a;
}
