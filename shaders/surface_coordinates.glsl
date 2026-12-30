// Only in scenes where a material, mask or pattern reads info.coordinates: the generator puts this file in place of the
// plain SurfaceInfo of shaders/surface.glsl, so scenes without row patterns keep exactly the code they had before.
//
// How a shape's surface is built, as a crocheted toy is made part by part: each part starts at a small ring at one end
// and its rows go round the part's own axis to the other end. A shape gives these through the optional entry
// 'SurfaceCoordinates coordinates(vec3 p)' of its node file; shapes without it give noSurfaceCoordinates().
struct SurfaceCoordinates
{
   float part;         // which piece of the shape the point belongs to, from 0 on; -1 when the shape does not say
   float along;        // mm over the surface from the part's start ring towards its other end
   float part_length;  // mm over the surface from the start ring to the end ring
   float around;       // 0..1 around the part's own axis, with the seam (0 and 1) on the back
   float ring;         // mm: the length of the row through the point
   float ring_growth;  // how many mm the row grows per mm along: the ring a little further along is about
                       // ring + ring_growth * distance
};

SurfaceCoordinates noSurfaceCoordinates()
{
   return SurfaceCoordinates(-1.0, 0.0, 0.0, 0.0, 0.0, 0.0);
}

// the surface's direction in the shape's space where the generator knows it (a Surface Map in Box (by surface) mode
// reads it), else zero
vec3 surface_shape_normal = vec3(0.0);

const float surface_tau = 6.2831853;

// where a layer laid out Along the surface sees the point: mm round the part from the side opposite the seam, mm along
// the part. Shapes without coordinates keep the point they have.
vec3 surfaceLayout(SurfaceCoordinates at, vec3 otherwise)
{
   return (at.part >= 0.0) ? vec3((at.around - 0.5) * at.ring, at.along, 0.0) : otherwise;
}

// 0..1 around an axis, for a point given across it (across.y towards the back): the seam lies on the back, the front
// is at 0.5
float surfaceAround(vec2 across)
{
   return fract(atan(-across.x, -across.y) / surface_tau + 0.5);
}

// the coordinates on a ball of the given radius around the origin, its rows round z from the pole at -z
SurfaceCoordinates ballSurfaceCoordinates(vec3 p, float radius)
{
   float polar = acos(clamp(-p.z / max(length(p), 1.0e-6), -1.0, 1.0));
   return SurfaceCoordinates(
      0.0, polar * radius, 0.5 * surface_tau * radius, surfaceAround(p.xy), surface_tau * radius * sin(polar), surface_tau * cos(polar)
   );
}

struct SurfaceInfo
{
   vec3 position;                   // world, mm
   vec3 local;                      // where the layer's pattern is laid out, by its space setting: the shape as placed
                                    // (object), its own space after its modifiers (follow modifiers) or the world
                                    // position (world)
   vec3 normal;                     // world, unit length
   SurfaceCoordinates coordinates;  // at the point, when the shape says how its surface is built and the node reads it
};
