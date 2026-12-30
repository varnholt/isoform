// The look of the nearest surface, for scenes where no place shows more than one look: shaders/surfacetracking.glsl keeps
// a list instead. Some graphics drivers need minutes for values that every shape may write and every group may take back,
// so map() only finds out which shape is nearest. Asked for the same point again, that shape alone writes its record.
const float NO_SHAPE = -1.0;
float surface_id = NO_SHAPE;   // the nearest shape of what was evaluated last
float recorded_id = NO_SHAPE;  // the shape that writes its record
int surface_slot_count = 0;    // stays 0, there is no list

struct SurfaceRecord
{
   int look;
   int look_base;
   vec3 point;   // the one its look sees
   float shape;  // the shape's own distance
   float part;
};
SurfaceRecord surface_record = SurfaceRecord(-1, 0, vec3(0.0), 0.0, 0.0);

// whether the next map(), at the same point as the last one, records the surface
void recordSurface(bool wanted)
{
   recorded_id = wanted ? surface_id : NO_SHAPE;
}

void trackShape(int id, int look, int look_base, vec3 q, float shape_d)
{
   surface_id = float(id);
   if (surface_id == recorded_id)
   {
      surface_record = SurfaceRecord(look, look_base, q, shape_d, surface_part);
   }
   surface_part = 0.0;
}

// modifiers moved the surface to distance d: upper material layers show near either one
void trackMovedSurface(float d)
{
   if (surface_id == recorded_id)
   {
      surface_record.shape = min(abs(surface_record.shape), abs(d));
   }
}

// a member at distance b was added to what lies at distance a
float nearerShape(float a, float b, float id_a)
{
   return (b < a) ? surface_id : id_a;
}

// Heaped ground (see heapedground.glsl) measures shapes without their Surface Noise, and needs to know how much shorter
// than the height above the surface the safe distance of a noisy ground is.
bool smooth_shapes = false;
bool heap_collecting = false;  // the group evaluated next adds its members' heaps instead of returning a distance
float distance_shortening = 1.0;
float ground_shortening = 1.0;
