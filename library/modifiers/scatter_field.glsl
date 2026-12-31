// @node scatter_field
// @name Scatter Field
// @category Repeat
// @icon grid_array
// @param density float scalar 20 min=0.0001 label="Copies per 100 x 100 mm"
// @param area float count 0 choices="Rectangle|Circle" label="Area"
// @param area_size vec2 length 200 200 min=0.001 label="Area width / depth"
// @param edge float length 40 min=0 label="Soft edge"
// @param size_range vec2 scalar 0.7 1.3 min=0.01 label="Smallest / largest"
// @param turn float angle 360 min=0 max=360 label="Random turn"
// @param tilt float angle 0 min=0 max=180 label="Random tilt"
// @param sink float length 0 label="Sink depth"
// @param disorder float scalar 0.85 min=0 max=1 label="Disorder"
// @param patches float scalar 0 min=0 max=1 label="In patches"
// @param patch_size float length 100 min=0.1 label="Patch size"
// @param brightness float scalar 0 min=0 max=1 label="Brightness variation"
// @param hue float angle 0 min=0 max=180 label="Hue variation"
// @param seed float count 1 min=0 label="Seed"
// @param follow_slope bool scalar 1 label="Lie with the slope"
// @param room vec2 length 10 20 min=0.001 label="Original radius / height"

// Thousands of copies for the price of a few: the ground is divided into square cells, each cell holds one copy with a
// place, size, turn, tilt and colour of its own, and only the copies near a point are looked at. On a group every copy
// is one of the group's members, picked at random. The originals stand on z = 0 with their middle on the Z axis and
// have to fit into the room given for them. In patches gathers them in loose patches with bare ground between, by leaving
// copies out: the density is then that within the patches.

const float field_no_ground = -1.0e8;  // heights below this say that there is no ground
const int field_most_rings = 3;        // cells looked at around the nearest one, at most
const float field_free_step = 0.25;    // the least distance to the copies left out, as a share of a cell
const float field_clear = 4.5;         // that distance where cells allow it, mm: shading looks this far for shade
const float field_box_step = 1.5;      // in cells: only further out than this the box round all copies stands in for
                                       // them; closer it would cast a soft shadow of its own

// three random numbers 0..1 for a cell; integers, so every graphics card makes the same field
vec3 fieldRandom(vec2 cell, float seed, int use)
{
   uvec3 v = uvec3(ivec3(ivec2(cell), int(seed) * 8 + use)) * 1664525u + 1013904223u;
   v.x += v.y * v.z;
   v.y += v.z * v.x;
   v.z += v.x * v.y;
   v ^= v >> 16u;
   v.x += v.y * v.z;
   v.y += v.z * v.x;
   v.z += v.x * v.y;
   return vec3(v >> 8u) / 16777216.0;
}

// the share of the copies that stay in a place; the same as patchShare() in src/core/scatter.cpp
float fieldPatchShare(vec2 at, float patches, float patch_size, float seed)
{
   vec2 q = vec2(0.8 * at.x + 0.6 * at.y, 0.8 * at.y - 0.6 * at.x) / patch_size;  // turned away from the axes
   vec2 cell = floor(q);
   vec2 f = smoothstep(vec2(0.0), vec2(1.0), q - cell);
   vec2 low = vec2(fieldRandom(cell, seed, 4).x, fieldRandom(cell + vec2(1.0, 0.0), seed, 4).x);
   vec2 high = vec2(fieldRandom(cell + vec2(0.0, 1.0), seed, 4).x, fieldRandom(cell + vec2(1.0, 1.0), seed, 4).x);
   float value = mix(mix(low.x, low.y, f.x), mix(high.x, high.y, f.x), f.y);
   return mix(1.0, smoothstep(0.45, 0.75, value), patches);
}

// v turned the shortest way that takes the unit vector up to +z
vec3 fieldUpright(vec3 v, vec3 up)
{
   if (up.z < -0.9999)
   {
      return vec3(v.x, -v.y, -v.z);
   }
   vec3 h = up + vec3(0.0, 0.0, 1.0);
   return v - h * (dot(v, h) / (1.0 + up.z)) + vec3(0.0, 0.0, 2.0 * dot(v, up));
}

struct FieldCells
{
   float side;      // of a cell
   float margin;    // free of copy centres along a cell's border
   float radius;    // of the sphere round an original's middle
   float largest;   // size of the largest copy; less than asked for where the cells are too small for it
   float overhang;  // how far a copy reaches sideways from its place
   float top;       // the highest point of a copy above its place, and the lowest
   float bottom;
   int rings;       // of cells to look at
};

FieldCells fieldCells(float density, vec2 size_range, float tilt, float sink, float disorder, int follow_slope, vec2 room, int ground)
{
   FieldCells c;
   c.side = 100.0 / sqrt(density);
   c.margin = 0.5 * c.side * (1.0 - disorder);
   c.radius = length(vec2(room.x, 0.5 * room.y));
   // on a slope the middle of a copy lies beside its place
   float lean = (follow_slope != 0) ? groundSteepness(ground) : 0.0;
   float middle = max(room.x, 0.5 * room.y);
   float reach = c.radius + lean * middle;
   float most = (float(field_most_rings) - field_free_step) * c.side + c.margin;
   c.largest = min(max(size_range.x, size_range.y), most / reach);
   c.overhang = c.largest * reach;
   bool upright = (tilt == 0.0) && (lean == 0.0);
   c.top = c.largest * (upright ? room.y : (middle + c.radius)) + abs(sink) * c.largest;
   c.bottom = -c.largest * (upright ? 0.0 : c.radius) - abs(sink) * c.largest;
   float clear = clamp(field_clear, field_free_step * c.side, 1.25 * c.side);
   c.rings = clamp(int(ceil((c.overhang - c.margin + clear) / c.side)), 1, field_most_rings);
   return c;
}

// how far beside (x) and above or below (y) the box round all copies the point is
vec2 fieldBox(vec3 p, FieldCells c, vec2 area_size, int ground)
{
   vec2 heights = groundRange(ground);
   vec2 beside = max(abs(p.xy) - 0.5 * area_size - c.overhang, 0.0);
   return vec2(length(beside), max(max(p.z - heights.y - c.top, heights.x + c.bottom - p.z), 0.0));
}

float fieldBoxReach(FieldCells c)
{
   return max(field_box_step * c.side, field_clear);
}

// how many copies may have to be looked at from here
int copyCount(vec3 p)
{
   FieldCells c = fieldCells(density, size_range, tilt, sink, disorder, follow_slope, room, ground);
   int across = 2 * c.rings + 1;
   return (length(fieldBox(p, c, area_size, ground)) > fieldBoxReach(c)) ? 0 : across * across;
}

// a distance no copy left out by copyCount and copyPlace is closer than
float copiesBeyond(vec3 p)
{
   FieldCells c = fieldCells(density, size_range, tilt, sink, disorder, follow_slope, room, ground);
   vec2 gap = fieldBox(p, c, area_size, ground);
   float outside = length(gap);
   if (outside > fieldBoxReach(c))
   {
      return outside;
   }
   vec2 in_cell = p.xy - c.side * floor(p.xy / c.side);
   vec2 border = min(in_cell, c.side - in_cell);
   float next_cells = min(border.x, border.y) + float(c.rings) * c.side + c.margin - c.overhang;
   return length(vec2(max(next_cells, gap.x), gap.y));
}

// the copy to look at; its size is 0 when there is none or when it is further away than nearest
CopyPlace copyPlace(vec3 p, int index, float nearest)
{
   CopyPlace place = CopyPlace(vec3(0.0), 0.0, 0.0, vec2(0.0));
   FieldCells c = fieldCells(density, size_range, tilt, sink, disorder, follow_slope, room, ground);
   // the nearest cell first, so most others are left out by their distance
   int across = 2 * c.rings + 1;
   int i = (index + (across * across) / 2) % (across * across);
   vec2 cell = floor(p.xy / c.side) + vec2(i % across - c.rings, i / across - c.rings);
   vec3 where = fieldRandom(cell, seed, 0);
   vec2 at = c.side * (cell + 0.5 + disorder * (where.xy - 0.5));
   if (length(p.xy - at) - c.overhang >= nearest)
   {
      return place;
   }
   // towards the edge of the area fewer and fewer cells keep their copy
   vec2 inside = 0.5 * area_size - abs(at);
   float inwards = min(inside.x, inside.y);
   if (area > 0.5)
   {
      inwards = (1.0 - length(2.0 * at / area_size)) * 0.5 * min(area_size.x, area_size.y);
   }
   float kept = (inwards <= 0.0) ? 0.0 : ((edge > 0.0) ? smoothstep(0.0, edge, inwards) : 1.0);
   if ((patches > 0.0) && (where.z < kept))
   {
      kept *= fieldPatchShare(at, patches, patch_size, seed);
   }
   if (where.z >= kept)
   {
      return place;
   }
   vec3 slope;
   float height = groundHeight(ground, at, slope);
   if (height < field_no_ground)
   {
      return place;
   }
   vec3 looks = fieldRandom(cell, seed, 1);
   vec3 lean = fieldRandom(cell, seed, 2);
   vec3 tint = fieldRandom(cell, seed, 3);
   float size = min(mix(size_range.x, size_range.y, looks.x), c.largest);

   vec3 v = p - vec3(at, height);
   if (follow_slope != 0)
   {
      v = fieldUpright(v, slope);
   }
   // a copy leans about its middle, which lies as high as an ellipsoid of its room touching the ground
   float angle = tilt * lean.x;
   v.z -= size * (length(vec2(room.x * sin(angle), 0.5 * room.y * cos(angle))) - sink);
   float apart = length(v) - size * c.radius;
   if (apart >= nearest)
   {
      return place;
   }
   float towards = 6.28318531 * lean.y;
   v = fieldUpright(v, vec3(sin(angle) * vec2(cos(towards), sin(towards)), cos(angle)));
   float turned = turn * looks.y;
   v.xy = vec2(cos(turned) * v.x + sin(turned) * v.y, cos(turned) * v.y - sin(turned) * v.x);

   place.point = v / size + vec3(0.0, 0.0, 0.5 * room.y);
   place.size = size;
   place.pick = looks.z;
   place.tint = vec2(brightness, hue) * (2.0 * tint.xy - 1.0);
   return place;
}
