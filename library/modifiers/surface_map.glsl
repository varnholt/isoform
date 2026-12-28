// @node surface_map
// @name Surface Map
// @category Surface
// @icon surface_map
// @param mode float count 0 choices="From shape|Planar|Box|Cylinder|Sphere|Along curve|Along skeleton limb|Box (by surface)" label="Mapping"
// @param tile vec2 scalar 1 1 min=0.01 label="Tile"
// @param offset vec2 scalar 0 0 label="Offset"
// @param rotation float angle 0 label="Rotation"
// @param gizmo_position vec3 length 0 0 0 label="Gizmo position"
// @param gizmo_rotation vec3 angle 0 0 0 label="Gizmo rotation"
// @param gizmo_size vec3 length 40 40 40 min=0.01 label="Gizmo size"
// @param bend float angle 90 label="Curve bend"

// Says how patterns that follow a shape's surface (Crochet, the surface checker, exported texture coordinates) lie on
// it, like 3ds Max's UVW Map modifier. The shape itself does not change.
//   From shape           the shape's own coordinates (parts, rows round each part); tile, offset and rotation still apply
//   Planar               straight through the gizmo along its Z axis
//   Box                  from whichever side of the gizmo's box faces the point, each side a part of its own
//   Cylinder             rows round the gizmo's Z axis, from its bottom up
//   Sphere               rows round the gizmo's Z axis, from the pole at its bottom to the one at its top
//   Along curve          like Cylinder, with the axis bent by Curve bend towards the gizmo's X axis over its height
//   Along skeleton limb  the shape's own parts, each running from where it joins the part it hangs on to its tip
//   Box (by surface)     like Box, but where the surface runs side-on to the nearest side it takes the side it faces,
//                        so a long bonnet maps from the top and not stretched from the front; surfaces facing inwards,
//                        and points where the surface's direction is unknown, work as Box
// Tile repeats the pattern this many times across the gizmo (or round and along each part); offset moves it by a
// share of one repeat; rotation turns it about the mapping's axis, which moves the seam. The pattern keeps its own
// millimetres in every mode, so stitches stay the same size wherever the gizmo is.

const int surface_map_from_shape = 0;
const int surface_map_planar = 1;
const int surface_map_box = 2;
const int surface_map_cylinder = 3;
const int surface_map_sphere = 4;
const int surface_map_along_curve = 5;
const int surface_map_along_limb = 6;
const int surface_map_box_by_surface = 7;

// the point in the gizmo's space: its position, then its rotation (X, then Y, then Z, as object transforms) undone
vec3 surfaceMapGizmoPoint(vec3 p, vec3 position, vec3 turn)
{
   vec3 q = p - position;
   vec3 c = cos(turn);
   vec3 s = sin(turn);
   q.xy = vec2(c.z * q.x + s.z * q.y, -s.z * q.x + c.z * q.y);
   q.xz = vec2(c.y * q.x - s.y * q.z, s.y * q.x + c.y * q.z);
   q.yz = vec2(c.x * q.y + s.x * q.z, -s.x * q.y + c.x * q.z);
   return q;
}

// a distance along that repeats every period, counted from 0 at the start of each repeat
float surfaceMapRepeat(float along, float period)
{
   return along - period * floor(along / period);
}

// rows along a straight strip: u across it (mm from its middle), v up it (mm from its bottom edge); width and height
// are one repeat. Around grows towards -u, as it does round a ball seen from outside (rows run up, around runs to
// the left), so a decal reads the same way round on every kind of map.
SurfaceCoordinates surfaceMapStrip(float part, float u, float v, float width, float height, vec2 shift)
{
   return SurfaceCoordinates(
      part, surfaceMapRepeat(v + shift.y * height, height), height, fract(-u / width + 0.5 + shift.x), width, 0.0
   );
}

// round an axis: around 0..1 with the seam on the back (+y), radius from the axis
SurfaceCoordinates surfaceMapRound(vec2 across, float along, float part_length, vec2 tiles, vec2 shift)
{
   float height = part_length / tiles.y;
   return SurfaceCoordinates(
      0.0,
      surfaceMapRepeat(along + shift.y * height, height),
      height,
      fract(surfaceAround(across) * tiles.x + shift.x),
      surface_tau * length(across) / tiles.x,
      0.0
   );
}

// tile, offset and rotation on coordinates that already run round parts: the repeats stay within each part, so tile 1
// keeps a part's end ring where it was
SurfaceCoordinates surfaceMapRetiled(SurfaceCoordinates c, vec2 tiles, vec2 shift, float turn)
{
   if (c.part < 0.0)
   {
      return c;
   }
   float height = c.part_length / tiles.y;
   float along = c.along + shift.y * height;
   along -= height * min(floor(along / height), max(ceil(tiles.y) - 1.0, 0.0));
   return SurfaceCoordinates(
      c.part,
      along,
      height,
      fract(c.around * tiles.x + shift.x + turn / surface_tau),
      c.ring / tiles.x,
      c.ring_growth / tiles.x
   );
}

// the axis (0 x, 1 y, 2 z) along which a direction reaches furthest
int surfaceMapLongestAxis(vec3 reach)
{
   return (reach.x >= reach.y) ? ((reach.x >= reach.z) ? 0 : 2) : ((reach.y >= reach.z) ? 1 : 2);
}

// the box's side facing out along the axis on the side of facing (its sign), each side a part of its own
SurfaceCoordinates surfaceMapBoxSide(vec3 q, vec3 size, vec2 tiles, vec2 shift, int axis, float facing)
{
   float side = (facing < 0.0) ? -1.0 : 1.0;
   float part = float(2 * axis) + ((side < 0.0) ? 1.0 : 0.0);
   // each side is seen from outside, so the pattern reads the right way round on all six
   if (axis == 0)
   {
      return surfaceMapStrip(part, side * q.y, q.z + 0.5 * size.z, size.y / tiles.x, size.z / tiles.y, shift);
   }
   if (axis == 1)
   {
      return surfaceMapStrip(part, -side * q.x, q.z + 0.5 * size.z, size.x / tiles.x, size.z / tiles.y, shift);
   }
   return surfaceMapStrip(part, side * q.x, q.y + 0.5 * size.y, size.x / tiles.x, size.y / tiles.y, shift);
}

// the side of the gizmo's box the point lies nearest to
SurfaceCoordinates surfaceMapBox(vec3 q, vec3 size, vec2 tiles, vec2 shift)
{
   int axis = surfaceMapLongestAxis(abs(q) / max(size, vec3(1.0e-3)));
   return surfaceMapBoxSide(q, size, tiles, shift, axis, q[axis]);
}

// Box, but where the surface runs side-on to the side the point lies nearest to (the front of a long bonnet, nearest
// to the box's front), the side the surface faces instead, so the pattern does not stretch. A surface facing back
// towards the box's middle (a door's inner panel, a seat under the roof) keeps its nearest side: taking the side it
// faces would show that side's pattern a second time, inside. normal is the surface's direction in the gizmo's space,
// zero where it is not known.
SurfaceCoordinates surfaceMapBoxBySurface(vec3 q, vec3 normal, vec3 size, vec2 tiles, vec2 shift)
{
   int axis = surfaceMapLongestAxis(abs(q) / max(size, vec3(1.0e-3)));
   float facing = (q[axis] < 0.0) ? -1.0 : 1.0;
   float length_squared = dot(normal, normal);
   if (length_squared > 1.0e-12)
   {
      vec3 n = normal * inversesqrt(length_squared);
      if (abs(n[axis]) < 0.5)
      {
         axis = surfaceMapLongestAxis(abs(n));
         facing = n[axis];
      }
   }
   return surfaceMapBoxSide(q, size, tiles, shift, axis, facing);
}

SurfaceCoordinates surfaceMapSphere(vec3 q, vec2 tiles, vec2 shift)
{
   float radius = max(length(q), 1.0e-3);
   SurfaceCoordinates c = ballSurfaceCoordinates(q, radius);
   return surfaceMapRetiled(c, tiles, shift, 0.0);
}

// the cylinder's axis bent into an arc: it starts at the gizmo's bottom, goes up its Z axis and turns by bend towards X
SurfaceCoordinates surfaceMapAlongCurve(vec3 q, float height, float bend, vec2 tiles, vec2 shift)
{
   const float straight = 1.0e-3;
   if (abs(bend) < straight)
   {
      return surfaceMapRound(q.xy, q.z + 0.5 * height, height, tiles, shift);
   }
   if (bend < 0.0)
   {
      q.x = -q.x;
      bend = -bend;
   }
   float arc_radius = height / bend;
   vec2 from_centre = vec2(q.x - arc_radius, q.z + 0.5 * height);
   float angle = atan(from_centre.y, -from_centre.x);
   return surfaceMapRound(vec2(arc_radius - length(from_centre), q.y), angle * arc_radius, height, tiles, shift);
}

// every part but the first (a Skeleton's body) turned to run from where it joins towards its tip
SurfaceCoordinates surfaceMapFromJoints(SurfaceCoordinates c)
{
   if (c.part <= 0.0)
   {
      return c;
   }
   return SurfaceCoordinates(c.part, c.part_length - c.along, c.part_length, fract(1.0 - c.around), c.ring, -c.ring_growth);
}

SurfaceCoordinates coordinates(vec3 p, SurfaceCoordinates shape)
{
   int kind = int(mode + 0.5);
   if (kind == surface_map_from_shape)
   {
      return surfaceMapRetiled(shape, tile, offset, rotation);
   }
   if (kind == surface_map_along_limb)
   {
      return surfaceMapRetiled(surfaceMapFromJoints(shape), tile, offset, rotation);
   }
   vec3 q = surfaceMapGizmoPoint(p, gizmo_position, gizmo_rotation);
   // the rotation spins the projection about the gizmo's Z axis
   q.xy = vec2(cos(rotation) * q.x + sin(rotation) * q.y, -sin(rotation) * q.x + cos(rotation) * q.y);
   vec3 size = max(gizmo_size, vec3(1.0e-3));
   if (kind == surface_map_planar)
   {
      return surfaceMapStrip(0.0, q.x, q.y + 0.5 * size.y, size.x / tile.x, size.y / tile.y, offset);
   }
   if (kind == surface_map_box)
   {
      return surfaceMapBox(q, size, tile, offset);
   }
   if (kind == surface_map_box_by_surface)
   {
      // the direction is turned as the point is, without the move
      vec3 n = surfaceMapGizmoPoint(surface_shape_normal, vec3(0.0), gizmo_rotation);
      n.xy = vec2(cos(rotation) * n.x + sin(rotation) * n.y, -sin(rotation) * n.x + cos(rotation) * n.y);
      return surfaceMapBoxBySurface(q, n, size, tile, offset);
   }
   if (kind == surface_map_cylinder)
   {
      return surfaceMapRound(q.xy, q.z + 0.5 * size.z, size.z, tile, offset);
   }
   if (kind == surface_map_sphere)
   {
      return surfaceMapSphere(q, tile, offset);
   }
   return surfaceMapAlongCurve(q, size.z, bend, tile, offset);
}
