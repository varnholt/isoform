#include "core/shadergenerator.h"
#include "core/outlinecurve.h"
#include "core/skeleton.h"
#include "core/textoutline.h"

#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/matrix.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <tuple>
#include <utility>

#include "core/embeddedfiles.h"
#include "core/stackrules.h"

namespace
{
constexpr auto empty_distance = "1e9";  // what an empty group or scene reports: far away from everything
constexpr auto empty_surface = "Surface(1e9, vec3(0.0), 1.0, 0.0, vec3(0.0), 0.0, -1.0)";
constexpr auto default_look = "Look(vec3(0.75, 0.75, 0.78), 0.45, 0.0, vec3(0.0), 0.0)";  // a shape without material layers
// Layers above the base are only worked out near the shape's own surface; farther away the shape cannot show
// at the hit point (blends reach a few mm at most), and masks that measure the shape are costly.
constexpr auto layer_reach_mm = "8.0";
constexpr auto matrix_size = 16;
constexpr auto large_literal = 1e30f;  // stands in for infinite values, which GLSL cannot spell
constexpr auto short_precision = 6;    // digits tried first, so typical values stay readable
constexpr auto full_precision = 9;     // digits that always give back the same float

// a skipped object's box is grown by this share of its diagonal plus a minimum, so measuring and rounding errors never
// let the box cut into the object
constexpr auto bounds_padding_fraction = 0.02f;
constexpr auto bounds_padding_mm = 0.01f;
constexpr std::size_t member_values = 16;                  // numbers per member in a group's table (see writeMemberTable)
constexpr auto standard_category = "Standard Primitives";  // the shapes every viewport program can show
constexpr int grid_cells = 12;                             // a point list's grid of pieces, along its longer side (outlinecurve::pieceGrid)
constexpr std::size_t grid_entries = 2048;                 // piece indices a live point list keeps room for in its grid
// a list with Bezier handles has many short pieces and keeps room for this many times as many
constexpr std::size_t handle_grid_entries_factor = 8;
// a text's grid of pieces has more cells, its letters are small next to the whole line; room is kept in steps of these
constexpr int text_grid_cells = 48;
// the most values one constant array of baked point lists holds; longer lists are split (see pointListCode)
constexpr std::size_t baked_chunk_size = 1024;
constexpr std::size_t text_piece_room = 256;
constexpr std::size_t text_entry_room = 4096;
// the cost view's counters (COST_VIEW, see ViewportSettings::cost_stage)
constexpr auto cost_declarations =
   "#ifdef COST_VIEW\n"
   "int cost_stage = 0;  // what map() is evaluated for: 0 view ray, 1 shadow, 2 normal and occlusion, 3 glass\n"
   "uint cost_calls[4] = uint[4](0u, 0u, 0u, 0u);\n"
   "uint cost_parts[4] = uint[4](0u, 0u, 0u, 0u);  // parts computed, by the same kinds\n"
   "bool cost_sampled = false;  // this pixel adds its parts to cost_per_part\n"
   "// for object id i: [2i] how often it was computed, [2i + 1] the GPU clock ticks it took, in units of 2^COST_TIME_SHIFT\n"
   "#ifndef ISOFORM_GL41\n"
   "layout(std430, binding = 3) buffer CostPerPart\n{\n   uint cost_per_part[];\n};\n"
   "#endif\n"
   "const int COST_TIME_SHIFT = 6;\n"
   "#endif\n\n";
// the outline's pieces, built from its points on the CPU (outlinecurve::pieces) with a bounding circle each
constexpr auto point_list_piece_code = R"(int pointListPieceCount(int list)
{
   return int(SOURCE[int(SOURCE[list + 1] + 0.5)] + 0.5);
}

void pointListPiece(int list, int i, out vec2 start, out vec2 tangent, out vec2 end, out vec3 bound)
{
   int k = int(SOURCE[list + 1] + 0.5) + 2 + 9 * i;
   start = vec2(SOURCE[k], SOURCE[k + 1]);
   tangent = vec2(SOURCE[k + 2], SOURCE[k + 3]);
   end = vec2(SOURCE[k + 4], SOURCE[k + 5]);
   bound = vec3(SOURCE[k + 6], SOURCE[k + 7], SOURCE[k + 8]);
}

// the pieces to read for x (outlinecurve::pieceGrid): returns how many and sets where their indices start, and the
// cell's anchor (x, y, and 1 inside the chords or -1 outside), or returns -1 when x is outside the grid or in a cell
// that reads every piece
int pointListCell(int list, vec2 x, out int first, out vec3 anchor)
{
   int g = int(SOURCE[int(SOURCE[list + 1] + 0.5) + 1] + 0.5);
   first = 0;
   anchor = vec3(0.0);
   int columns = int(SOURCE[g + 3] + 0.5);
   vec2 c = floor((x - vec2(SOURCE[g], SOURCE[g + 1])) * SOURCE[g + 2]);
   if ((columns == 0) || (c.x < 0.0) || (c.y < 0.0) || (c.x >= float(columns)) || (c.y >= SOURCE[g + 4]))
   {
      return -1;
   }
   int cell = g + 5 + 5 * (int(c.y) * columns + int(c.x));
   if (SOURCE[cell + 1] < 0.0)
   {
      return -1;
   }
   first = int(SOURCE[cell] + 0.5);
   anchor = vec3(SOURCE[cell + 2], SOURCE[cell + 3], SOURCE[cell + 4]);
   return int(SOURCE[cell + 1] + 0.5);
}

int pointListCellPiece(int k)
{
   return int(SOURCE[k] + 0.5);
}

// the bend of an arc from p, leaving along unit tangent t, to q: signed curvature (0 for a straight piece)
float outlineCurvature(vec2 p, vec2 t, vec2 q)
{
   vec2 u = q - p;
   return 2.0 * (t.x * u.y - t.y * u.x) / max(dot(u, u), 1e-12);
}

// one piece from p (leaving along unit tangent t) to q: a line, or a circular arc when it bends. Lowers d to the
// distance of x when closer; flips s when the crossing ray of x meets its chord, and again when x is in its bulge.
// With an anchor (o, from the piece grid) the crossing test runs on the segment from o to x instead of a ray: s then
// starts as the anchor's side.
void outlinePiece(vec2 x, vec2 p, vec2 t, vec2 q, vec3 bound, bool anchored, vec2 o, inout float d, inout float s)
{
   vec2 u = q - p;
   if (dot(u, u) < 1e-12)
   {
      return;
   }
   vec2 w = x - p;
   if (anchored)
   {
      // the chord separates o from x: its ends lie on either side of the line through o and x (an end on the line
      // counts to its left, as in iq's test), and o and x on either side of the chord (x on it counts as right of it,
      // as in the crossing test)
      vec2 e = x - o;
      bool p_left = e.x * (p.y - o.y) >= e.y * (p.x - o.x);
      bool q_left = e.x * (q.y - o.y) >= e.y * (q.x - o.x);
      bool x_left = u.x * w.y > u.y * w.x;
      bool o_left = u.x * (o.y - p.y) > u.y * (o.x - p.x);
      if ((p_left != q_left) && (x_left != o_left))
      {
         s = -s;
      }
   }
   else
   {
      // iq's crossing test on the chord
      bvec3 c = bvec3(x.y >= p.y, x.y < q.y, u.x * w.y > u.y * w.x);
      if (all(c) || all(not(c)))
      {
         s = -s;
      }
   }
   // beyond the circle around the piece and its chord by more than the nearest piece so far: this piece is not nearer,
   // and x is not in its bulge, so the result is exactly the same without measuring it
   if (length(x - bound.xy) - bound.z >= d)
   {
      return;
   }
   vec2 n = vec2(-t.y, t.x);
   float k = outlineCurvature(p, t, q);
   // is x in the arc's wedge (for a line: beside the piece)? The tests are scaled by k so a line needs no centre.
   float from_start = n.y * w.x - n.x * w.y;
   vec2 wu = w - u;
   float to_end = k * (w.x * u.y - w.y * u.x) + (n.x * wu.y - n.y * wu.x);
   bool major = dot(t, u) < 0.0;
   bool within = major ? ((from_start >= 0.0) || (to_end >= 0.0)) : ((from_start >= 0.0) && (to_end >= 0.0));
   // distance to the circle (|x - centre| - radius), written so it stays exact as k goes to 0
   float power = k * dot(w, w) - 2.0 * dot(w, n);
   float to_circle = abs(power) / (1.0 + length(k * w - n));
   d = min(d, within ? to_circle : min(length(w), length(x - q)));
   // inside the circle and on the side of the chord the arc bulges to (the right for k > 0); on the chord counts as
   // right of it, as in the crossing test. A piece bulging less than 1e-4 mm (its sagitta, k |u|^2 / 8) is a line:
   // rounding there would flip far away points.
   bool left = u.x * w.y > u.y * w.x;
   if ((abs(k) * dot(u, u) > 8e-4) && (k * power < 0.0) && (left == (k < 0.0)))
   {
      s = -s;
   }
}

// the signed distance from x to a list's pieces (negative inside): lines and arcs, so the nearest piece gives it
// exactly; inside by crossings, so several closed loops (the letters of a text, with their holes) work alike
float pointListDistance(int list, vec2 x)
{
   // inside the grid only the pieces listed for x's cell can change the result; outside it every piece is read
   int first;
   vec3 anchor;
   int listed = pointListCell(list, x, first, anchor);
   bool anchored = listed >= 0;
   int n = anchored ? listed : pointListPieceCount(list);
   float d = 1e20;
   float s = anchored ? -anchor.z : 1.0;
   for (int j = 0; j < n; ++j)
   {
      int i = anchored ? pointListCellPiece(first + j) : j;
      vec2 start;
      vec2 tangent;
      vec2 end;
      vec3 bound;
      pointListPiece(list, i, start, tangent, end, bound);
      outlinePiece(x, start, tangent, end, bound, anchored, anchor.xy, d, s);
   }
   return s * d;
}

)";

// a skeleton's links, built from its balls on the CPU (skeleton::links) with a bounding sphere each
constexpr auto ball_list_code = R"(int ballListLinkCount(int list)
{
   return int(SOURCE[list] + 0.5);
}

void ballListLink(int list, int i, out vec4 a, out vec4 b, out vec4 bound)
{
   int k = list + 1 + 14 * i;
   a = vec4(SOURCE[k], SOURCE[k + 1], SOURCE[k + 2], SOURCE[k + 3]);
   b = vec4(SOURCE[k + 4], SOURCE[k + 5], SOURCE[k + 6], SOURCE[k + 7]);
   bound = vec4(SOURCE[k + 8], SOURCE[k + 9], SOURCE[k + 10], SOURCE[k + 11]);
}

// the links that hang from the ball at link i's second end: the first one and how many
ivec2 ballListChildren(int list, int i)
{
   int k = list + 1 + 14 * i;
   return ivec2(int(SOURCE[k + 12] + 0.5), int(SOURCE[k + 13] + 0.5));
}

)";

// mapSurface() walks the same distance functions as map() with surface_tracking set: every shape records where it
// was evaluated, and every group folds its members' records with the weights of their operations. The looks are only
// computed afterwards, for the few shapes whose weight is left. A tree of whole surfaces, one per object, made the
// viewport program of a big scene several times larger and slower to build.
// A shape's record: its object id, its look function and where that reads its values, its weight, the point its look
// sees and its own distance (material layers use it).
constexpr auto surface_tracking_code = R"(const int SURFACE_SLOTS = 8;
bool surface_tracking = false;
int surface_slot_count = 0;
int surface_slot_id[SURFACE_SLOTS];
int surface_slot_look[SURFACE_SLOTS];
int surface_slot_look_base[SURFACE_SLOTS];
float surface_slot_weight[SURFACE_SLOTS];
vec3 surface_slot_point[SURFACE_SLOTS];
float surface_slot_shape[SURFACE_SLOTS];
float surface_id = -1.0;  // the pick id of what was evaluated last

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
   surface_slot_count = i + 1;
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
         n++;
      }
   }
   surface_slot_count = n;
   return id;
}

)";

// with COST_VIEW defined, map() counts its evaluations per pixel for the viewport's cost view
constexpr auto cost_count = "#ifdef COST_VIEW\n   cost_calls[cost_stage]++;\n#endif\n";
constexpr auto lift_entry = "lift";

// a sculpted object's distance: its grid read with the hardware's trilinear filter; outside the grid, the border value
// plus the distance to the grid's box
// Trilinear reads leave the gradient jumping at every cell, which shades a sculpt like sand. Near the surface the
// distance comes from a cubic B-spline instead, built from eight linear reads (Sigg and Hadwiger, GPU Gems 2,
// chapter 20); it blends back to trilinear between 1.5 and 2.5 cells away.
// what the animated code builds its moving parts with (generateAnimatedSceneCode); same order and maths as
// skeleton::rotationMatrix and Transform::toParent
constexpr auto animation_helper_code = R"(mat3 jointRotation(vec3 degrees)
{
   vec3 r = radians(degrees);
   vec3 c = cos(r);
   vec3 s = sin(r);
   mat3 x = mat3(1.0, 0.0, 0.0, 0.0, c.x, s.x, 0.0, -s.x, c.x);
   mat3 y = mat3(c.y, 0.0, -s.y, 0.0, 1.0, 0.0, s.y, 0.0, c.y);
   mat3 z = mat3(c.z, s.z, 0.0, -s.z, c.z, 0.0, 0.0, 0.0, 1.0);
   return z * y * x;
}

mat4 inverseTransform(vec3 position, vec3 degrees, vec3 scale)
{
   mat3 linear = mat3(1.0 / scale.x, 0.0, 0.0, 0.0, 1.0 / scale.y, 0.0, 0.0, 0.0, 1.0 / scale.z) * transpose(jointRotation(degrees));
   return mat4(vec4(linear[0], 0.0), vec4(linear[1], 0.0), vec4(linear[2], 0.0), vec4(-(linear * position), 1.0));
}

)";
// values of one skeleton link in a ball list: both end balls, the bounding sphere, and the links hanging from it
constexpr std::size_t values_per_link = 14;
// writes one posed skeleton link into the ball list, as skeleton::links stores it; the links hanging from it stay
constexpr auto pose_link_code = R"(void poseLink(int k, vec3 a, float ra, vec3 b, float rb)
{
   point_lists[k] = a.x;
   point_lists[k + 1] = a.y;
   point_lists[k + 2] = a.z;
   point_lists[k + 3] = ra;
   point_lists[k + 4] = b.x;
   point_lists[k + 5] = b.y;
   point_lists[k + 6] = b.z;
   point_lists[k + 7] = rb;
   vec3 centre = 0.5 * (a + b);
   point_lists[k + 8] = centre.x;
   point_lists[k + 9] = centre.y;
   point_lists[k + 10] = centre.z;
   point_lists[k + 11] = 0.5 * length(b - a) + max(ra, rb);
}

)";
constexpr auto sampled_volume_code = R"(float sampledVolume(sampler3D volume, vec3 p, vec3 origin, vec3 samples, float cell)
{
   vec3 last = origin + (samples - 1.0) * cell;
   vec3 q = clamp(p, origin, last);
   vec3 coord = (q - origin) / cell;
   float d = texture(volume, (coord + 0.5) / samples).r;
   float near_surface = 1.0 - smoothstep(1.5 * cell, 2.5 * cell, abs(d));
   if (near_surface > 0.0)
   {
      vec3 i = floor(coord);
      vec3 f = coord - i;
      vec3 f2 = f * f;
      vec3 f3 = f2 * f;
      vec3 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0;
      vec3 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
      vec3 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
      vec3 w3 = f3 / 6.0;
      vec3 g0 = w0 + w1;
      vec3 g1 = w2 + w3;
      vec3 t0 = (i - 1.0 + w1 / g0 + 0.5) / samples;
      vec3 t1 = (i + 1.0 + w3 / g1 + 0.5) / samples;
      float c000 = texture(volume, vec3(t0.x, t0.y, t0.z)).r;
      float c100 = texture(volume, vec3(t1.x, t0.y, t0.z)).r;
      float c010 = texture(volume, vec3(t0.x, t1.y, t0.z)).r;
      float c110 = texture(volume, vec3(t1.x, t1.y, t0.z)).r;
      float c001 = texture(volume, vec3(t0.x, t0.y, t1.z)).r;
      float c101 = texture(volume, vec3(t1.x, t0.y, t1.z)).r;
      float c011 = texture(volume, vec3(t0.x, t1.y, t1.z)).r;
      float c111 = texture(volume, vec3(t1.x, t1.y, t1.z)).r;
      float z0 = g0.y * (g0.x * c000 + g1.x * c100) + g1.y * (g0.x * c010 + g1.x * c110);
      float z1 = g0.y * (g0.x * c001 + g1.x * c101) + g1.y * (g0.x * c011 + g1.x * c111);
      d = mix(d, g0.z * z0 + g1.z * z1, near_surface);
   }
   return d + length(p - q);
}

)";

// with COST_VIEW defined, a part's distance function counts that it was computed, per pixel, and on sampled pixels
// also per part with the time it took (see CostPerPart; not on OpenGL 4.1, which has no atomics or GPU clock)
std::string costPartStart(const std::string& object_id)
{
   return "#ifdef COST_VIEW\n   cost_parts[cost_stage]++;\n#ifndef ISOFORM_GL41\n   if (cost_sampled) atomicAdd(cost_per_part[2 * " +
          object_id + "], 1u);\n   uint cost_started = clock2x32ARB().x;\n#endif\n#endif\n";
}

std::string costPartEnd(const std::string& object_id)
{
   return "#if defined(COST_VIEW) && !defined(ISOFORM_GL41)\n   if (cost_sampled) atomicAdd(cost_per_part[2 * " + object_id +
          " + 1], (clock2x32ARB().x - cost_started) >> COST_TIME_SHIFT);\n#endif\n";
}
constexpr auto profile_function = "profile";
/// \brief the prefix of a node kind's renamed entry functions and the entry functions it may define.
struct EntryNames
{
   const char* prefix;
   std::vector<const char*> entries;
};

EntryNames entryNamesFor(NodeKind kind)
{
   switch (kind)
   {
      case NodeKind::Primitive:
         return {"prim", {"sdf"}};
      case NodeKind::Modifier:
         // the lift is renamed per object, since each one calls its own profile
         return {"mod", {"warp", "adjust", "warp2d", "adjust2d"}};
      case NodeKind::Operation:
         return {"op", {"combine", "weight"}};
      case NodeKind::Profile:
         return {"prof", {"sdf2d"}};
      case NodeKind::Material:
         return {"mat", {"material"}};
      case NodeKind::Mask:
         return {"mask", {"mask"}};
   }
   return {"node", {}};
}

const char* kindName(NodeKind kind)
{
   switch (kind)
   {
      case NodeKind::Primitive:
         return "primitive";
      case NodeKind::Modifier:
         return "modifier";
      case NodeKind::Operation:
         return "operation";
      case NodeKind::Profile:
         return "profile";
      case NodeKind::Material:
         return "material";
      case NodeKind::Mask:
         return "mask";
   }
   return "node";
}

/// \brief turns a node id into a GLSL identifier part: lowercase letters, digits and single underscores.
/// Double underscores are reserved in GLSL, so runs of them collapse.
std::string identifierToken(std::string_view id)
{
   std::string token;
   for (const auto c : id)
   {
      const auto valid = (std::isalnum(static_cast<unsigned char>(c)) != 0);
      const auto next = valid ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '_';
      if ((next == '_') && (token.empty() || (token.back() == '_')))
      {
         continue;
      }
      token += next;
   }
   while (!token.empty() && (token.back() == '_'))
   {
      token.pop_back();
   }
   return token.empty() ? std::string("node") : token;
}

/// \brief writes a float so GLSL reads it as a float, short where that loses nothing.
std::string floatLiteral(float value)
{
   if (std::isnan(value))
   {
      value = 0.0f;
   }
   else if (std::isinf(value))
   {
      value = (value > 0.0f) ? large_literal : -large_literal;
   }

   char buffer[64];
   std::snprintf(buffer, sizeof(buffer), "%.*g", short_precision, value);
   if (std::strtof(buffer, nullptr) != value)
   {
      std::snprintf(buffer, sizeof(buffer), "%.*g", full_precision, value);
   }

   std::string text(buffer);
   if (text.find('.') == std::string::npos)
   {
      const auto exponent = text.find('e');
      if (exponent == std::string::npos)
      {
         text += ".0";
      }
      else
      {
         text.insert(exponent, ".0");
      }
   }
   return text;
}

/// \brief rewrites every SOURCE[index] of code as a call function(index), brackets inside the index included.
std::string readThrough(const std::string& code, const std::string& function)
{
   constexpr std::string_view source = "SOURCE[";
   std::string result;
   std::vector<bool> is_call;  // per open bracket: was it a SOURCE[
   for (std::size_t i = 0; i < code.size(); ++i)
   {
      if (code.compare(i, source.size(), source) == 0)
      {
         result += function + "(";
         is_call.push_back(true);
         i += source.size() - 1;
      }
      else if (code[i] == '[')
      {
         result += '[';
         is_call.push_back(false);
      }
      else if ((code[i] == ']') && !is_call.empty())
      {
         result += is_call.back() ? ')' : ']';
         is_call.pop_back();
      }
      else
      {
         result += code[i];
      }
   }
   return result;
}

std::string joined(const std::vector<std::string>& parts)
{
   std::string text;
   for (const auto& part : parts)
   {
      if (!text.empty())
      {
         text += ", ";
      }
      text += part;
   }
   return text;
}

/// \brief returns where the definition of a function starts and ends in node code, or nothing.
std::optional<std::pair<std::size_t, std::size_t>> functionSpan(const std::string& code, const char* return_type, const char* name)
{
   std::smatch match;
   const std::regex definition(std::string(R"((^|[\n;}])[ \t]*)") + return_type + R"(\s+)" + name + R"(\s*\()");
   if (!std::regex_search(code, match, definition))
   {
      return std::nullopt;
   }
   const auto start = static_cast<std::size_t>(match.position(0) + match.length(1));
   auto position = code.find('{', start);
   if (position == std::string::npos)
   {
      return std::nullopt;
   }
   auto depth = 0;
   for (; position < code.size(); ++position)
   {
      depth += (code[position] == '{') ? 1 : ((code[position] == '}') ? -1 : 0);
      if (depth == 0)
      {
         return std::make_pair(start, position + 1);
      }
   }
   return std::nullopt;
}

/// \brief renames the definitions of one entry function and appends the parameter list to their arguments.
std::string renameDefinition(const std::string& code, const char* entry, const std::string& new_name, const std::string& parameter_list)
{
   // a return type in front tells a definition from a call
   const std::regex definition("\\b(float|vec2|vec3|Look)(\\s+)" + std::string(entry) + "\\s*\\(([^)]*)\\)");
   std::string renamed;
   auto rest = code.cbegin();
   for (std::sregex_iterator it(code.cbegin(), code.cend(), definition), end; it != end; ++it)
   {
      const auto& match = *it;
      const auto fixed_arguments = match[3].str();
      const auto has_fixed_arguments = (fixed_arguments.find_first_not_of(" \t\r\n") != std::string::npos);
      const auto separator = (has_fixed_arguments && !parameter_list.empty()) ? ", " : "";
      renamed.append(rest, match[0].first);
      renamed += match[1].str() + match[2].str() + new_name + "(" + fixed_arguments + separator + parameter_list + ")";
      rest = match[0].second;
   }
   renamed.append(rest, code.cend());
   return renamed;
}

/// \brief true unless every Look the material builds has no transmission: shadow rays then need not compute it.
/// Code it cannot read through (a Look built field by field, or none built at all) counts as see-through.
bool canBeSeeThrough(const NodeType& material)
{
   const auto& code = material.code;
   if (code.find(".transmission") != std::string::npos)
   {
      return true;
   }
   static const std::regex constructor(R"(\bLook\s*\()");
   auto built = false;
   for (std::sregex_iterator it(code.cbegin(), code.cend(), constructor), end; it != end; ++it)
   {
      built = true;
      // split the arguments at the commas outside brackets
      std::vector<std::string> arguments(1);
      auto depth = 0;
      for (auto position = static_cast<std::size_t>(it->position(0) + it->length(0)); position < code.size(); ++position)
      {
         const auto c = code[position];
         if ((c == ')') && (depth == 0))
         {
            break;
         }
         depth += ((c == '(') ? 1 : 0) - ((c == ')') ? 1 : 0);
         if ((c == ',') && (depth == 0))
         {
            arguments.emplace_back();
            continue;
         }
         if (!std::isspace(static_cast<unsigned char>(c)))
         {
            arguments.back() += c;
         }
      }
      if ((arguments.size() >= 5) && (arguments[4] != "0.0") && (arguments[4] != "0"))
      {
         return true;
      }
   }
   return !built;
}

/// \brief returns a function name for template code that depends on the code alone, not on the order the scene
/// lists its objects in: adding a part elsewhere keeps the names, and with them the program.
std::string templateName(const char* prefix, const std::string& key)
{
   std::uint64_t hash = 14695981039346656037ull;  // FNV-1a
   for (const auto c : key)
   {
      hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
   }
   char digits[17];
   std::snprintf(digits, sizeof(digits), "%016llx", static_cast<unsigned long long>(hash));
   return std::string(prefix) + std::string(digits, 10);
}

std::string parameterList(const NodeType& type)
{
   std::vector<std::string> declarations;
   for (const auto& spec : type.parameters)
   {
      declarations.push_back(std::string(glslTypeName(spec.type)) + " " + spec.name);
   }
   return joined(declarations);
}

/// \brief returns the largest length parameter of a node, e.g. a blend radius or an offset.
float largestLength(const NodeType& type, const NodeInstance& instance)
{
   auto largest = 0.0f;
   for (auto i = 0u; i < type.parameters.size(); ++i)
   {
      if (type.parameters[i].unit != ParameterUnit::Length)
      {
         continue;
      }
      const auto value = glm::abs((i < instance.values.size()) ? instance.values[i] : type.parameters[i].default_value);
      largest = std::max({largest, value.x, value.y, value.z});
   }
   return largest;
}

/// \brief how a group's members may be skipped while the point is far from their boxes.
struct CullContext
{
   bool allowed = true;   //!< false below a warp: its stretching makes world boxes say nothing about local distances
   float stretch = 1.0f;  //!< world millimetres per unit of the group's own space, at most
   float pull = 0.0f;     //!< how far modifiers above may move a distance towards zero, in the group's units
};

/// \brief a node instance ready to call: its type and the GLSL expressions of its parameter values.
struct NodeCall
{
   const NodeType* type = nullptr;
   std::string arguments;  //!< ", a, b" after the fixed arguments; empty when the node has no parameters
};

/// \brief how a parent computes an object's distance: function(point + arguments).
struct ObjectCall
{
   std::string function;
   std::string arguments;  //!< ", a, b" after the point
   std::string kind;       //!< live code: the shape or group template a group's member table names
   std::size_t base = 0;   //!< live code: where the object's values start in P[]
   std::string look;       //!< the shape's look template, empty without a look
   std::size_t look_base = 0;

   std::string at(const std::string& point) const
   {
      return function + "(" + point + arguments + ")";
   }
};

/// \brief one combined child of a group: its id and how it joins the children before it.
struct GroupMember
{
   int id = 0;
   ObjectCall call;
   bool distance_only = false;
   NodeCall operation;                       //!< no type for the base
   std::string skip_distance;                //!< expression of the distance to the member's box in group units; empty when never skipped
   std::string skip_margin;                  //!< the member is skipped while skip_distance exceeds |d| plus this
   std::string operation_kind;               //!< live code: the operation template, empty for the base
   std::size_t operation_base = 0;           //!< live code: where the operation's values start in P[]
   std::optional<std::array<float, 8>> box;  //!< live code: lo, hi, to group units, margin; nothing when never skipped
};

/// \brief a light in world space, ready for the generated code.
struct CollectedLight
{
   Light light;
   glm::vec3 position{0.0f};
   glm::vec3 direction{0.0f, 0.0f, -1.0f};  //!< the way the rays travel
   bool casts_shadow = false;               //!< only the first few shadow casters are kept, for speed
   std::vector<const SceneObject*> chain;   //!< the objects from the root down to the light, which place it
};

constexpr auto max_shadow_lights = 2;

/// \brief walks the tree and collects the visible lights in world space, parents first, at most Light::max_in_scene of them.
void collectLights(
   const SceneObject& object,
   const glm::mat4& parent_matrix,
   bool parent_visible,
   std::vector<CollectedLight>& lights,
   std::size_t& skipped,
   std::vector<const SceneObject*>& chain
)
{
   const bool visible = parent_visible && object.visible;
   if (!visible)
   {
      return;
   }
   chain.push_back(&object);
   const glm::mat4 world = parent_matrix * object.transform.toParent();
   if (object.kind == SceneObject::Kind::Light)
   {
      if (lights.size() < static_cast<std::size_t>(Light::max_in_scene))
      {
         CollectedLight collected;
         collected.light = object.light;
         collected.position = glm::vec3(world[3]);
         const auto direction = glm::vec3(world * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f));
         if (glm::length(direction) > 0.0f)
         {
            collected.direction = glm::normalize(direction);
         }
         collected.chain = chain;
         lights.push_back(collected);
      }
      else
      {
         ++skipped;
      }
   }
   else
   {
      for (const auto& child : object.children)
      {
         collectLights(child, world, visible, lights, skipped, chain);
      }
   }
   chain.pop_back();
}

/// \brief puts cast_shadows on the first shadow-casting lights only.
void limitShadowLights(std::vector<CollectedLight>& lights)
{
   int casters = 0;
   for (auto& light : lights)
   {
      light.casts_shadow = light.light.cast_shadows && (casters < max_shadow_lights);
      casters += light.casts_shadow ? 1 : 0;
   }
}

/// \brief a vec3 GLSL literal.
std::string vec3Literal(const glm::vec3& value)
{
   return "vec3(" + floatLiteral(value.x) + ", " + floatLiteral(value.y) + ", " + floatLiteral(value.z) + ")";
}

constexpr auto light_float_stride = 16;  // floats per light in the live parameter buffer

/// \brief finds the chain of objects from the root down to an id.
bool findPath(const SceneObject& object, int id, std::vector<const SceneObject*>& path)
{
   path.push_back(&object);
   if (object.id == id)
   {
      return true;
   }
   for (const auto& child : object.children)
   {
      if (findPath(child, id, path))
      {
         return true;
      }
   }
   path.pop_back();
   return false;
}

SceneObject withoutChildren(const SceneObject& object)
{
   SceneObject copy;
   copy.id = object.id;
   copy.name = object.name;
   copy.kind = object.kind;
   copy.visible = true;
   copy.shape = object.shape;
   copy.operation = object.operation;
   copy.modifiers = object.modifiers;
   copy.transform = object.transform;
   copy.material = object.material;
   copy.volume = object.volume;
   copy.sculpt_mask = object.sculpt_mask;
   copy.sculpt_paint = object.sculpt_paint;
   copy.light = object.light;
   return copy;
}

/// \brief builds the code for one scene; one instance per generateSceneCode call.
class SceneCodeBuilder
{
public:
   SceneCodeBuilder(
      const NodeLibrary& library,
      ParameterBinding binding,
      const ObjectBoundsMap* bounds,
      GroupLayout groups,
      const Animation* animation = nullptr
   )
       : _library(library),
         _binding(binding),
         _tables((binding == ParameterBinding::Live) && (groups != GroupLayout::Unrolled)),
         _standard_shapes(_tables && (groups == GroupLayout::Editing)),
         _bounds(bounds),
         _animation(animation)
   {
      if (_animation != nullptr)
      {
         for (std::size_t i = 0; i < _animation->tracks.size(); ++i)
         {
            const AnimationTrack& track = _animation->tracks[i];
            if (!track.keys.empty())
            {
               _track_of.emplace(std::make_pair(track.object_id, track.target), i);
            }
         }
      }
   }

   GeneratedScene build(const Scene& scene)
   {
      const auto& root = scene.root();
      const auto live = (_binding == ParameterBinding::Live);
      if (live)
      {
         // where the root group and the lights start in P[], so neither is written into the code
         _parameters.insert(_parameters.end(), {0.0f, 0.0f});
      }
      auto root_call = emitObject(root, CullContext{});
      if (_standard_shapes)
      {
         emitStandardShapes();
      }
      const auto root_included = root_call.has_value();
      if (_tables && root_included)
      {
         _parameters[0] = static_cast<float>(root_call->base);
         root_call->arguments = ", int(P[0])";
      }

      std::vector<CollectedLight> lights;
      std::size_t skipped_lights = 0;
      std::vector<const SceneObject*> chain;
      collectLights(root, glm::mat4(1.0f), true, lights, skipped_lights, chain);
      if (skipped_lights > 0)
      {
         _warnings.push_back(
            std::to_string(skipped_lights) + " light(s) are left out: a scene shines with at most " + std::to_string(Light::max_in_scene) +
            " lights"
         );
      }
      limitShadowLights(lights);
      // before the animation code is put together: moving lights add tracks to it
      const auto light_code = lightCode(lights);
      std::string code;
      if (_binding == ParameterBinding::Live)
      {
         code += "layout(std430, binding = 0) readonly buffer SceneParameters\n{\n   float P[];\n};\n\n";
      }
      code +=
         "struct Surface\n{\n   float distance;\n   vec3 color;\n   float roughness;\n   float metallic;\n   vec3 emission;\n   "
         "float transmission;\n   float object_id;\n};\n\n";
      code += embeddedText("shaders/surface.glsl") + "\n";
      code += embeddedText("shaders/sdf.glsl") + "\n";
      if (!_images.empty() || _images_left_out)
      {
         code += embeddedText("shaders/image_mapping.glsl") + "\n";
         for (size_t i = 0; i < _images.size(); ++i)
         {
            code += "layout(binding = " + std::to_string(i + 2) + ") uniform sampler2D layer_image_" + std::to_string(i) + ";\n";
         }
      }
      code += preludeCode();
      code += pointListCode();
      code += animationCode();
      code += libraryCode();
      code += _volume_declarations;
      code += light_code;
      const auto kinds = templateNumbers();
      for (const auto& [slot, name] : _kind_fixups)
      {
         _parameters[slot] = static_cast<float>(kinds.at(name));
      }
      for (const auto& definitions : _definitions)
      {
         for (const auto& [name, definition] : definitions)
         {
            code += definition;
         }
      }
      code += _objects_code;
      if (_tables)
      {
         code += operationCode(kinds) + groupCode(kinds);
      }
      // skipped members measure their distance from the world point, which nested objects only see in local space
      const std::string remember_point = ((_bounds != nullptr) || (_binding == ParameterBinding::Live)) ? "   world_point = p;\n" : "";
      code += "float map(vec3 p)\n{\n" + std::string(costLive() ? cost_count : "") + remember_point + "   return " +
              (root_included ? root_call->at("p") : std::string(empty_distance)) + ";\n}\n\n";
      code += root_included ? surfaceCode(root_call->at("p"), remember_point, kinds)
                            : ("Surface trackedSurface(float d)\n{\n   return " + std::string(empty_surface) +
                               ";\n}\n\nSurface mapSurface(vec3 p)\n{\n   return " + std::string(empty_surface) +
                               ";\n}\n\nfloat mapTransmission(vec3 p)\n{\n   return 0.0;\n}\n");

      // the numbers of the look templates that baked code passes to its shapes
      for (const auto& [name, number] : kinds)
      {
         for (auto at = code.find(kindPlaceholder(name)); at != std::string::npos; at = code.find(kindPlaceholder(name), at))
         {
            code.replace(at, kindPlaceholder(name).size(), std::to_string(number));
         }
      }

      GeneratedScene result;
      result.code = std::move(code);
      result.parameters = std::move(_parameters);
      result.images = std::move(_images);
      result.errors = std::move(_errors);
      result.warnings = std::move(_warnings);
      result.volume_object_ids = std::move(_volume_ids);
      result.volumes = std::move(_volumes);
      result.animated = (_animation != nullptr);
      result.surface_colors = std::move(_surface_colors);
      return result;
   }

private:
   /// \brief true when the code may be built for the viewport's cost view (COST_VIEW): only the viewport's live code
   /// carries the counters, so exports and the samplers stay as they were.
   bool costLive() const
   {
      return _binding == ParameterBinding::Live;
   }

   std::string preludeCode() const
   {
      std::string code = std::string(costLive() ? cost_declarations : "") + surface_tracking_code;

      if ((_bounds != nullptr) || (_binding == ParameterBinding::Live))
      {
         code +=
            "vec3 world_point;\n\n"
            "float boxDistance(vec3 p, vec3 lo, vec3 hi)\n"
            "{\n"
            "   return length(max(max(lo - p, p - hi), 0.0));\n"
            "}\n\n";
      }

      if (_binding == ParameterBinding::Live)
      {
         std::vector<std::string> entries;
         for (auto i = 0; i < matrix_size; ++i)
         {
            entries.push_back("P[first + " + std::to_string(i) + "]");
         }
         code += "mat4 parameterMatrix(int first)\n{\n   return mat4(" + joined(entries) + ");\n}\n\n";
         if (_tables)
         {
            // the same buffer seen four numbers at a time, for the groups' member tables
            code += "layout(std430, binding = 0) readonly buffer SceneTables\n{\n   vec4 PV[];\n};\n\n";
         }
      }
      return code;
   }

   /// \brief a switch over value with the given cases; nothing when there are none
   static std::string switchCode(const std::string& value, const std::string& cases)
   {
      return cases.empty() ? std::string() : ("   switch (" + value + ")\n   {\n" + cases + "   }\n");
   }

   /// \brief live code: operationCombine() and operationWeight(), which a group's loop calls for its members
   std::string operationCode(const std::map<std::string, int>& kinds) const
   {
      std::string combine;
      std::string weight;
      for (const auto& [name, expressions] : _operations)
      {
         const auto label = "      case " + std::to_string(kinds.at(name)) + ":\n         return ";
         combine += label + expressions.first + ";\n";
         weight += label + expressions.second + ";\n";
      }
      return "float operationCombine(int operation, float a, float c, int b)\n{\n" + switchCode("operation", combine) +
             "   return min(a, c);\n}\n\nfloat operationWeight(int operation, float a, float c, int b)\n{\n" +
             switchCode("operation", weight) + "   return 0.0;\n}\n\n";
   }

   /// \brief live code: per nesting depth the member dispatch member_<depth>() and a copy of every group template whose
   /// members it computes, deepest first, so each function is defined before it is called.
   std::string groupCode(const std::map<std::string, int>& kinds) const
   {
      std::string code;
      for (auto depth = _deepest_group; depth >= 0; --depth)
      {
         const auto next = std::to_string(depth + 1);
         std::string cases;
         for (const auto& [name, definition] : _definitions[Template::Shape])
         {
            cases += "      case " + std::to_string(kinds.at(name)) + ":\n         return " + name + "(q, b, id, look, look_base);\n";
         }
         if (depth + 1 <= _deepest_group)
         {
            for (const auto& [name, definition] : _group_templates)
            {
               cases += "      case " + std::to_string(kinds.at(name)) + ":\n         return " + name + "_" + next + "(q, b);\n";
            }
         }
         code += "float member_" + next + "(int kind, vec3 q, int b, int id, int look, int look_base)\n{\n" + switchCode("kind", cases) +
                 "   return " + empty_distance + ";\n}\n\n";
         for (const auto& [name, definition] : _group_templates)
         {
            code +=
               std::regex_replace(std::regex_replace(definition, std::regex("@DEPTH@"), std::to_string(depth)), std::regex("@NEXT@"), next);
         }
      }
      return code;
   }

   /// \brief numbers the templates that code and member tables name: in name order, so the numbers depend on which
   /// templates the scene needs, not on where its objects are listed
   std::map<std::string, int> templateNumbers() const
   {
      std::set<std::string> names;
      for (const auto& [name, code] : _definitions[Template::Shape])
      {
         names.insert(name);
      }
      for (const auto& [name, code] : _definitions[Template::Look])
      {
         names.insert(name);
      }
      for (const auto& [name, code] : _group_templates)
      {
         names.insert(name);
      }
      for (const auto& [name, code] : _operations)
      {
         names.insert(name);
      }
      std::map<std::string, int> numbers;
      for (const auto& name : names)
      {
         numbers.emplace(name, static_cast<int>(numbers.size()));
      }
      return numbers;
   }

   /// \brief returns lookOf() and transmissionOf(), which dispatch to the shapes' look functions, and mapSurface() and
   /// mapTransmission(): the scene walked with surface_tracking set, then the looks of the shapes whose records are
   /// left, mixed by their weights. trackedSurface(d) is the second half alone, for a caller that walked the scene
   /// itself. Shadow rays only ask how see-through a surface is, and computing whole looks for
   /// them made the viewport much slower.
   std::string surfaceCode(const std::string& root_call, const std::string& remember_point, const std::map<std::string, int>& kinds) const
   {
      const auto dispatch = [&](const char* type, const char* name, const char* prefix, const std::string& fallback, Template which)
      {
         std::string cases;
         for (const auto& [look, code] : _definitions[which])
         {
            cases += "      case " + std::to_string(kinds.at(look)) + ":\n         return " + prefix + look + "(q, shape_d, b);\n";
         }
         return std::string(type) + " " + name + "(int look, int b, vec3 q, float shape_d)\n{\n" + switchCode("look", cases) +
                "   return " + fallback + ";\n}\n\n";
      };
      std::string code = dispatch("Look", "lookOf", "", default_look, Template::Look);
      code += dispatch("float", "transmissionOf", "transmission_", "0.0", Template::Transmission);
      code += "float trackSurfaces(vec3 p)\n{\n" + remember_point +
              "   surface_world = p;\n"
              "   surface_tracking = true;\n"
              "   surface_slot_count = 0;\n"
              "   float d = " +
              root_call +
              ";\n"
              "   surface_tracking = false;\n"
              "   return d;\n"
              "}\n\n";
      code +=
         "Surface trackedSurface(float d)\n"
         "{\n"
         "   Surface s = Surface(d, vec3(0.0), 0.0, 0.0, vec3(0.0), 0.0, surface_id);\n"
         "   float total = 0.0;\n"
         "   for (int i = 0; i < surface_slot_count; i++)\n"
         "   {\n"
         "      float w = surface_slot_weight[i];\n"
         "      Look look = lookOf(surface_slot_look[i], surface_slot_look_base[i], surface_slot_point[i], surface_slot_shape[i]);\n"
         "      s.color += w * look.color;\n"
         "      s.roughness += w * look.roughness;\n"
         "      s.metallic += w * look.metallic;\n"
         "      s.emission += w * look.emission;\n"
         "      s.transmission += w * look.transmission;\n"
         "      total += w;\n"
         "   }\n"
         "   if (total <= 0.0)\n"
         "   {\n"
         "      s.roughness = 1.0;\n"
         "      return s;\n"
         "   }\n"
         "   s.color /= total;\n"
         "   s.roughness /= total;\n"
         "   s.metallic /= total;\n"
         "   s.emission /= total;\n"
         "   s.transmission /= total;\n"
         "   return s;\n"
         "}\n\n"
         "Surface mapSurface(vec3 p)\n"
         "{\n"
         "   return trackedSurface(trackSurfaces(p));\n"
         "}\n\n";
      code +=
         "float mapTransmission(vec3 p)\n"
         "{\n"
         "   trackSurfaces(p);\n"
         "   float transmission = 0.0;\n"
         "   float total = 0.0;\n"
         "   for (int i = 0; i < surface_slot_count; i++)\n"
         "   {\n"
         "      float w = surface_slot_weight[i];\n"
         "      transmission += w * transmissionOf(surface_slot_look[i], surface_slot_look_base[i], surface_slot_point[i], "
         "surface_slot_shape[i]);\n"
         "      total += w;\n"
         "   }\n"
         "   return (total > 0.0) ? transmission / total : 0.0;\n"
         "}\n";
      return code;
   }

   /// \brief GLSL for the scene lights: the struct, the count and sceneLight(i); in Live mode the light values sit in
   /// fixed slots of the parameter buffer, so moving or changing a light only changes values, not the code.
   std::string lightCode(const std::vector<CollectedLight>& lights)
   {
      std::string code =
         "struct SceneLight\n"
         "{\n"
         "   int type;\n"
         "   vec3 position;\n"
         "   vec3 direction;\n"
         "   vec3 color;\n"
         "   float intensity;\n"
         "   float range;\n"
         "   float cos_hotspot;\n"
         "   float cos_falloff;\n"
         "   float softness;\n"
         "   bool cast_shadows;\n"
         "};\n\n";
      code += "const int SCENE_LIGHT_COUNT = " + std::to_string(lights.size()) + ";\n";
      if (_binding == ParameterBinding::Live)
      {
         const auto base = static_cast<int>(_parameters.size());
         for (const auto& light : lights)
         {
            _parameters.push_back(static_cast<float>(static_cast<int>(light.light.type)));
            _parameters.insert(_parameters.end(), {light.position.x, light.position.y, light.position.z});
            _parameters.insert(_parameters.end(), {light.direction.x, light.direction.y, light.direction.z});
            _parameters.insert(_parameters.end(), {light.light.color.x, light.light.color.y, light.light.color.z});
            _parameters.insert(
               _parameters.end(),
               {light.light.intensity,
                light.light.range,
                std::cos(glm::radians(light.light.hotspot_degrees)),
                std::cos(glm::radians(light.light.falloff_degrees)),
                light.light.softness,
                light.casts_shadow ? 1.0f : 0.0f}
            );
         }
         _parameters[1] = static_cast<float>(base);
         const std::string at = "int(P[1]) + i * " + std::to_string(light_float_stride);
         code += "SceneLight sceneLight(int i)\n{\n   int b = " + at +
                 ";\n   return SceneLight(int(P[b] + 0.5), vec3(P[b + 1], P[b + 2], P[b + 3]), "
                 "vec3(P[b + 4], P[b + 5], P[b + 6]), vec3(P[b + 7], P[b + 8], P[b + 9]), "
                 "P[b + 10], P[b + 11], P[b + 12], P[b + 13], P[b + 14], P[b + 15] > 0.0);\n}\n\n";
         return code;
      }
      const auto moving = animateLightsCode(lights);
      code += std::string(moving.empty() ? "const " : "") + "SceneLight SCENE_LIGHTS[" +
              std::to_string(std::max<std::size_t>(lights.size(), 1)) + "] = SceneLight[" +
              std::to_string(std::max<std::size_t>(lights.size(), 1)) + "](\n";
      if (lights.empty())
      {
         code += "   SceneLight(0, vec3(0.0), vec3(0.0, 0.0, -1.0), vec3(1.0), 1.0, 1.0, 0.0, 0.0, 10.0, false)\n";
      }
      for (std::size_t i = 0; i < lights.size(); ++i)
      {
         const auto& light = lights[i];
         const auto type = static_cast<int>(light.light.type);
         const auto c = light.light.color;
         code += "   SceneLight(" + std::to_string(type) + ", " + vec3Literal(light.position) + ", " + vec3Literal(light.direction) + ", " +
                 vec3Literal(c) + ", " + floatLiteral(light.light.intensity) + ", " + floatLiteral(light.light.range) + ", " +
                 floatLiteral(std::cos(glm::radians(light.light.hotspot_degrees))) + ", " +
                 floatLiteral(std::cos(glm::radians(light.light.falloff_degrees))) + ", " + floatLiteral(light.light.softness) + ", " +
                 (light.casts_shadow ? "true" : "false") + ")" + ((i + 1 < lights.size()) ? ",\n" : "\n");
      }
      code += ");\n\n";
      code += moving;
      code += "SceneLight sceneLight(int i)\n{\n   return SCENE_LIGHTS[i];\n}\n\n";
      return code;
   }

   /// \brief in animated code: animateLights(), which moves the lights that tracks drive (their own transform, a group's
   /// around them, or their colour) to the scene time; empty when every light stands still.
   std::string animateLightsCode(const std::vector<CollectedLight>& lights)
   {
      if (_animation == nullptr)
      {
         return {};
      }
      std::string body;
      for (std::size_t i = 0; i < lights.size(); ++i)
      {
         const auto& light = lights[i];
         const auto moves =
            std::any_of(light.chain.begin(), light.chain.end(), [&](const SceneObject* object) { return transformAnimated(*object); });
         const auto light_id = light.chain.back()->id;
         const auto color = trackValue(light_id, "light.color");
         const auto at = "   SCENE_LIGHTS[" + std::to_string(i) + "].";
         if (moves)
         {
            // the world-to-light matrix is the light's own inverse first, then its parents' up to the root
            std::string inverse;
            for (auto object = light.chain.rbegin(); object != light.chain.rend(); ++object)
            {
               const auto& transform = (*object)->transform;
               const auto step = transformAnimated(**object)
                                    ? animatedInverse(**object)
                                    : ("inverseTransform(" + vec3Literal(transform.position) + ", " +
                                       vec3Literal(transform.rotation_degrees) + ", " + vec3Literal(transform.scale) + ")");
               inverse += (inverse.empty() ? "" : " * ") + step;
            }
            body += "   {\n      mat4 world = inverse(" + inverse + ");\n";
            body += "   " + at + "position = world[3].xyz;\n";
            body += "   " + at + "direction = normalize((world * vec4(0.0, 0.0, -1.0, 0.0)).xyz);\n   }\n";
         }
         if (color)
         {
            body += at + "color = max(" + *color + ", vec3(0.0));\n";
         }
      }
      if (body.empty())
      {
         return {};
      }
      _animated_lights = true;
      return "void animateLights()\n{\n" + body + "}\n\n";
   }

   /// \brief returns the helpers that read point lists: from P[] in Live mode, from a constant array in Baked mode.
   std::string pointListCode() const
   {
      if (!_uses_point_lists && !_uses_ball_lists)
      {
         return {};
      }
      std::string code;
      std::string source = "P";
      // a long constant array is more than some drivers accept in one constructor (a text's many pieces): then the
      // values are split over several arrays and read through a function
      const auto chunked =
         (_binding == ParameterBinding::Baked) && (_baked_points.size() > baked_chunk_size) && !_uses_ball_lists && !_animated_point_lists;
      if (chunked)
      {
         std::string reader = "float pointListValue(int i)\n{\n";
         for (std::size_t start = 0; start < _baked_points.size(); start += baked_chunk_size)
         {
            const auto end = std::min(start + baked_chunk_size, _baked_points.size());
            std::vector<std::string> numbers;
            for (auto i = start; i < end; ++i)
            {
               numbers.push_back(floatLiteral(_baked_points[i]));
            }
            const auto name = "point_lists_" + std::to_string(start / baked_chunk_size);
            const auto size = std::to_string(end - start);
            code += "const float " + name + "[" + size + "] = float[" + size + "](" + joined(numbers) + ");\n";
            // clamped, as compilers check constant indices even in branches that are never taken
            reader += "   if (i < " + std::to_string(end) + ")\n   {\n      return " + name + "[clamp(i - " + std::to_string(start) +
                      ", 0, " + std::to_string(end - start - 1) + ")];\n   }\n";
         }
         code += "\n" + reader + "   return 0.0;\n}\n\n";
      }
      else if (_binding == ParameterBinding::Baked)
      {
         std::vector<std::string> numbers;
         for (const auto value : _baked_points)
         {
            numbers.push_back(floatLiteral(value));
         }
         const auto size = std::to_string(_baked_points.size());
         source = "point_lists";
         // a posed skeleton's links are written by animateScene(), so the list cannot be constant then
         code += std::string(_animated_point_lists ? "" : "const ") + "float point_lists[" + size + "] = float[" + size + "](" +
                 joined(numbers) + ");\n\n";
      }
      if (_uses_point_lists)
      {
         std::string lists = "int pointListCount(int list)\n{\n   return int(SOURCE[list] + 0.5);\n}\n\n";
         lists +=
            "vec3 pointListPoint(int list, int i)\n{\n   int k = list + 2 + 3 * i;\n   return vec3(SOURCE[k], SOURCE[k + 1], SOURCE[k + "
            "2]);\n}\n\n";
         lists += point_list_piece_code;
         code += chunked ? readThrough(lists, "pointListValue") : std::regex_replace(lists, std::regex("SOURCE"), source);
      }
      if (_uses_ball_lists)
      {
         code += std::regex_replace(std::string(ball_list_code), std::regex("SOURCE"), source);
      }
      return code;
   }

   /// \brief returns the number that starts a point list: its count and where its pieces start, then x, y and rounding
   /// per point; where the pieces start their count, then per piece its start, tangent, end and bounding circle
   /// (outlinecurve::pieces, outlinecurve::boundingCircle), so the shader does not build them for every evaluation.
   /// Live mode keeps room for max_list_points, so moving, adding and removing points only changes values, never the
   /// code. A list with Bezier handles keeps room for all of them flattened, so only its first handle changes the code.
   std::string pointList(const std::vector<glm::vec3>& points)
   {
      constexpr int pieces_per_point = 3;  // the biarc into each point and the arc of its rounded corner
      constexpr std::size_t values_per_piece = 9;
      _uses_point_lists = true;
      const auto flat = outlinecurve::flatten(points);
      const auto count = static_cast<int>(flat.size());
      const auto live = (_binding == ParameterBinding::Live);
      auto& target = live ? _parameters : _baked_points;
      const auto first = target.size();
      const int capacity =
         !live ? count : (outlinecurve::hasHandles(points) ? max_list_points * outlinecurve::bezier_steps : max_list_points);
      const auto pieces_start = first + 2 + 3 * static_cast<std::size_t>(capacity);
      target.push_back(static_cast<float>(count));
      target.push_back(static_cast<float>(pieces_start));
      for (auto i = 0; i < count; ++i)
      {
         target.insert(target.end(), {flat[i].x, flat[i].y, flat[i].z});
      }
      target.resize(pieces_start, 0.0f);
      const auto pieces = outlinecurve::pieces(flat);
      const auto piece_capacity = live ? static_cast<std::size_t>(pieces_per_point * capacity) : pieces.size();
      const auto grid_start = pieces_start + 2 + values_per_piece * piece_capacity;
      target.push_back(static_cast<float>(pieces.size()));
      target.push_back(static_cast<float>(grid_start));
      for (const auto& piece : pieces)
      {
         const auto bound = outlinecurve::boundingCircle(piece);
         target.insert(
            target.end(),
            {piece.start.x, piece.start.y, piece.tangent.x, piece.tangent.y, piece.end.x, piece.end.y, bound.x, bound.y, bound.z}
         );
      }
      target.resize(grid_start, 0.0f);
      const auto entry_capacity = outlinecurve::hasHandles(points) ? handle_grid_entries_factor * grid_entries : grid_entries;
      pieceGrid(target, live ? outlinecurve::pieceGrid(pieces, grid_cells) : outlinecurve::PieceGrid{}, live, entry_capacity);
      return live ? slotIndex(first) : std::to_string(first);
   }

   /// \brief returns the number that starts a text's list: the same layout as a point list (pointList) without points,
   /// holding the pieces of its letters 1 high (textoutline::pieces); the shader scales them. Live mode rounds the room
   /// for pieces and grid entries up, so most edits of the text and its spacing only change values.
   std::string textList(const std::string& text, float spacing, int alignment)
   {
      constexpr std::size_t values_per_piece = 9;
      _uses_point_lists = true;
      const auto live = (_binding == ParameterBinding::Live);
      auto& target = live ? _parameters : _baked_points;
      const auto first = target.size();
      const auto pieces = textoutline::pieces(text, spacing, static_cast<textoutline::Alignment>(std::clamp(alignment, 0, 2)));
      const auto pieces_start = first + 2;
      target.push_back(0.0f);  // no points
      target.push_back(static_cast<float>(pieces_start));
      const auto roundUp = [](std::size_t value, std::size_t step) { return ((value + step) / step) * step; };
      const auto piece_capacity = live ? roundUp(pieces.size(), text_piece_room) : pieces.size();
      const auto grid_start = pieces_start + 2 + values_per_piece * piece_capacity;
      target.push_back(static_cast<float>(pieces.size()));
      target.push_back(static_cast<float>(grid_start));
      for (const auto& piece : pieces)
      {
         const auto bound = outlinecurve::boundingCircle(piece);
         target.insert(
            target.end(),
            {piece.start.x, piece.start.y, piece.tangent.x, piece.tangent.y, piece.end.x, piece.end.y, bound.x, bound.y, bound.z}
         );
      }
      target.resize(grid_start, 0.0f);
      const auto grid = live ? outlinecurve::pieceGrid(pieces, text_grid_cells) : outlinecurve::PieceGrid{};
      pieceGrid(target, grid, live, roundUp(grid.entries.size(), text_entry_room), text_grid_cells);
      return live ? slotIndex(first) : std::to_string(first);
   }

   /// \brief appends a point list's grid of pieces (outlinecurve::pieceGrid): origin, cells per mm, columns and rows,
   /// per cell where its piece indices start, how many (-1: every piece) and its anchor (x, y, 1 inside or -1 outside),
   /// then the indices. Live mode keeps room for grid_cells squared cells and entry_capacity indices; a grid that does
   /// not fit is left out, as in Baked mode, where exports stay small: then every evaluation reads every piece.
   static void pieceGrid(
      std::vector<float>& target,
      const outlinecurve::PieceGrid& grid,
      bool live,
      std::size_t entry_capacity,
      int max_cells = grid_cells
   )
   {
      constexpr std::size_t values_per_cell = 5;
      const auto start = target.size();
      const auto cells = static_cast<std::size_t>(grid.columns * grid.rows);
      const auto fits = (grid.entries.size() <= entry_capacity);
      const auto entries_start = start + 5 + values_per_cell * (live ? static_cast<std::size_t>(max_cells * max_cells) : cells);
      target.insert(
         target.end(),
         {grid.origin.x, grid.origin.y, 1.0f / grid.cell_size, static_cast<float>(fits ? grid.columns : 0), static_cast<float>(grid.rows)}
      );
      if (fits)
      {
         for (std::size_t i = 0; i < cells; ++i)
         {
            target.insert(
               target.end(),
               {static_cast<float>(entries_start + grid.first[i]),
                static_cast<float>(grid.count[i]),
                grid.anchor[i].x,
                grid.anchor[i].y,
                grid.anchor_inside[i] ? 1.0f : -1.0f}
            );
         }
         target.resize(entries_start, 0.0f);
         for (const auto entry : grid.entries)
         {
            target.push_back(static_cast<float>(entry));
         }
      }
      if (live)
      {
         target.resize(entries_start + entry_capacity, 0.0f);
      }
   }

   /// \brief returns the number that starts a ball list: its link count, then per link (skeleton::links) the first
   /// end and its radius, the second end and its radius, the bounding sphere, and the first and number of the links
   /// that hang from its second end. Live mode keeps room for
   /// max_skeleton_balls links, so editing the balls only changes values, never the code.
   std::string ballList(const std::vector<SkeletonBall>& balls, int object_id)
   {
      _uses_ball_lists = true;
      const auto live = (_binding == ParameterBinding::Live);
      auto& target = live ? _parameters : _baked_points;
      const auto first = target.size();
      const auto links = skeleton::links(skeleton::posed(balls));
      if (!live)
      {
         animatePose(balls, object_id, first);
      }
      target.push_back(static_cast<float>(links.size()));
      for (const auto& link : links)
      {
         target.insert(
            target.end(),
            {link.a.x,
             link.a.y,
             link.a.z,
             link.ra,
             link.b.x,
             link.b.y,
             link.b.z,
             link.rb,
             link.bound.x,
             link.bound.y,
             link.bound.z,
             link.bound.w,
             static_cast<float>(link.first_child),
             static_cast<float>(link.child_count)}
         );
      }
      if (live)
      {
         target.resize(first + 1 + values_per_link * static_cast<std::size_t>(max_skeleton_balls), 0.0f);
      }
      return live ? slotIndex(first) : std::to_string(first);
   }

   /// \brief returns the library code of every used node type with its entry functions renamed.
   std::string libraryCode() const
   {
      std::string code;
      for (const auto& [id, type] : _used_types)
      {
         code += "// " + std::string(kindName(type->kind)) + " " + id + "\n";
         code += renamedCode(*type);
         if (code.back() != '\n')
         {
            code += '\n';
         }
         code += '\n';
      }
      return code;
   }

   std::string entryFunctionName(const NodeType& type, const char* entry) const
   {
      // registering here keeps names valid whatever order the caller's arguments are evaluated in
      markUsed(type);
      return std::string(entryNamesFor(type.kind).prefix) + "_" + _tokens.at(type.id) + "_" + entry;
   }

   /// \brief renames the entry function definitions and appends the node's parameters to their argument lists.
   /// Helper functions keep their names; node files must give them unique ones.
   std::string renamedCode(const NodeType& type) const
   {
      auto code = type.code;
      if (type.kind == NodeKind::Material)
      {
         static const std::regex constructor(R"(\bLook\s*\()");
         code = std::regex_replace(code, constructor, "materialLook(");
      }
      if (type.has_lift)
      {
         // the lift is written per object with its profile call filled in; see liftFunction
         if (const auto span = functionSpan(code, "float", lift_entry))
         {
            code.erase(span->first, span->second - span->first);
         }
      }
      const auto parameters = parameterList(type);
      for (const auto* entry : entryNamesFor(type.kind).entries)
      {
         code = renameDefinition(code, entry, entryFunctionName(type, entry), parameters);
      }
      return code;
   }

   /// \brief returns a lift's function for one object, calling that object's profile function.
   std::string liftFunction(const NodeType& type, const std::string& name, const std::string& profile_name) const
   {
      const auto span = functionSpan(type.code, "float", lift_entry);
      if (!span)
      {
         return {};
      }
      // the lift passes on b, where the object's values start (see slotIndex), to its profile
      const auto parameters = parameterList(type);
      const auto code = renameDefinition(
         type.code.substr(span->first, span->second - span->first), lift_entry, name, parameters.empty() ? "int b" : parameters + ", int b"
      );
      return std::regex_replace(code, std::regex(std::string("\\b") + profile_function + "\\s*\\("), profile_name + "(b, ") + "\n\n";
   }

   void addError(const SceneObject& object, const std::string& message)
   {
      _errors.push_back("object \"" + object.name + "\" (id " + std::to_string(object.id) + "): " + message);
   }

   /// \brief finds a node's type and checks it has the right kind; reports an error otherwise.
   const NodeType* resolve(const SceneObject& object, const NodeInstance& instance, NodeKind kind)
   {
      const auto* type = _library.find(instance.type_id);
      if (type == nullptr)
      {
         addError(object, "unknown " + std::string(kindName(kind)) + " \"" + instance.type_id + "\"");
         return nullptr;
      }
      // a profile stands in for a primitive: the lift above it makes it a solid
      const auto profile_shape = (kind == NodeKind::Primitive) && (type->kind == NodeKind::Profile);
      if ((type->kind != kind) && !profile_shape)
      {
         addError(object, "\"" + instance.type_id + "\" is not a " + kindName(kind));
         return nullptr;
      }
      auto has_entry = true;
      switch (type->kind)
      {
         case NodeKind::Primitive:
            has_entry = type->has_sdf;
            break;
         case NodeKind::Operation:
            has_entry = type->has_combine;
            break;
         case NodeKind::Profile:
            has_entry = type->has_sdf2d;
            break;
         case NodeKind::Material:
            has_entry = type->has_material;
            break;
         case NodeKind::Mask:
            has_entry = type->has_mask;
            break;
         case NodeKind::Modifier:
            break;
      }
      if (!has_entry)
      {
         addError(object, "\"" + instance.type_id + "\" has no entry function");
         return nullptr;
      }
      return type;
   }

   void markUsed(const NodeType& type) const
   {
      if (_used_types.count(type.id) != 0)
      {
         return;
      }
      _used_types.emplace(type.id, &type);

      // two ids can give the same token (e.g. "a-b" and "a_b"); a number keeps their functions apart
      const std::string prefix = entryNamesFor(type.kind).prefix;
      const auto base = identifierToken(type.id);
      auto token = base;
      for (auto suffix = 2; _taken_tokens.count(prefix + token) != 0; ++suffix)
      {
         token = base + std::to_string(suffix);
      }
      _taken_tokens.insert(prefix + token);
      _tokens.emplace(type.id, token);
   }

   /// \brief returns the GLSL expression for a slot in P[]: the plain index, or while code for a template is written
   /// (_template_base set) its offset from the template's argument b, so equal code can be shared between objects.
   std::string slotIndex(std::size_t index) const
   {
      if (!_template_base)
      {
         return std::to_string(index);
      }
      return "b + " + std::to_string(index - *_template_base);
   }

   /// \brief returns the GLSL expression for one number: a slot in P[] (Live) or a literal (Baked).
   std::string number(float value)
   {
      if (_binding == ParameterBinding::Baked)
      {
         return floatLiteral(value);
      }
      const auto index = _parameters.size();
      _parameters.push_back(value);
      return "P[" + slotIndex(index) + "]";
   }

   std::string vector3(const glm::vec3& value)
   {
      const auto x = number(value.x);
      const auto y = number(value.y);
      const auto z = number(value.z);
      return "vec3(" + x + ", " + y + ", " + z + ")";
   }

   std::string parameterValue(const ParameterSpec& spec, glm::vec3 value)
   {
      if (spec.unit == ParameterUnit::Angle)
      {
         value = glm::radians(value);
      }
      switch (spec.type)
      {
         case ParameterType::Float:
            return number(value.x);
         case ParameterType::Vec2:
         {
            const auto x = number(value.x);
            const auto y = number(value.y);
            return "vec2(" + x + ", " + y + ")";
         }
         case ParameterType::Vec3:
            return vector3(value);
         case ParameterType::Points:
         case ParameterType::Balls:
         case ParameterType::Text:
            break;  // makeCall passes point and ball lists and texts
         case ParameterType::Bool:
         {
            const auto flag = (value.x != 0.0f);
            if (_binding == ParameterBinding::Baked)
            {
               return flag ? "1" : "0";
            }
            return "int(" + number(flag ? 1.0f : 0.0f) + ")";
         }
      }
      return number(value.x);
   }

   /// \brief returns the call arguments of a node. object_id and node ("shape", "operation", "modifier.<index>") say
   /// which animation tracks drive its parameters in animated code.
   NodeCall makeCall(const NodeType& type, const NodeInstance& instance, int object_id = -1, const std::string& node = {})
   {
      markUsed(type);
      NodeCall call;
      call.type = &type;
      for (auto i = 0u; i < type.parameters.size(); ++i)
      {
         const auto& spec = type.parameters[i];
         if (spec.type == ParameterType::Points)
         {
            call.arguments += ", " + pointList(instance.points);
            continue;
         }
         if (spec.type == ParameterType::Text)
         {
            // spacing and alignment shape the layout on the CPU, so the shader only reads the finished pieces
            const auto valueOf = [&](const char* name)
            {
               const auto index = type.parameterIndex(name);
               return ((index >= 0) && (static_cast<std::size_t>(index) < instance.values.size())) ? instance.values[index].x : 0.0f;
            };
            call.arguments += ", " + textList(instance.text, valueOf("spacing"), static_cast<int>(std::lround(valueOf("align"))));
            continue;
         }
         if (spec.type == ParameterType::Balls)
         {
            call.arguments += ", " + ballList(instance.balls, object_id);
            continue;
         }
         if (const auto animated = node.empty() ? std::nullopt : trackValue(object_id, node + "." + spec.name))
         {
            call.arguments += ", " + animatedParameter(spec, *animated);
            continue;
         }
         const auto value = (i < instance.values.size()) ? instance.values[i] : spec.default_value;
         call.arguments += ", " + parameterValue(spec, value);
      }
      return call;
   }

   /// \brief the GLSL of a parameter driven by a track's value (a vec3 global).
   static std::string animatedParameter(const ParameterSpec& spec, const std::string& value)
   {
      std::string expression = value;
      if (spec.type == ParameterType::Float)
      {
         expression += ".x";
      }
      else if (spec.type == ParameterType::Vec2)
      {
         expression += ".xy";
      }
      if (spec.type == ParameterType::Bool)
      {
         return "int(" + value + ".x > 0.5)";  // the editor's rule too (animation::apply)
      }
      return (spec.unit == ParameterUnit::Angle) ? ("radians(" + expression + ")") : expression;
   }

   /// \brief in animated code: the global holding a track's value at the scene time, or nothing when the value is not
   /// animated. The track's function and the global are declared on first use.
   std::optional<std::string> trackValue(int object_id, const std::string& target)
   {
      if (_animation == nullptr)
      {
         return std::nullopt;
      }
      const auto found = _track_of.find({object_id, target});
      if (found == _track_of.end())
      {
         return std::nullopt;
      }
      const auto name = "anim_" + std::to_string(found->second);
      if (_declared_tracks.insert(found->second).second)
      {
         const AnimationTrack& track = _animation->tracks[found->second];
         std::string function = "// object " + std::to_string(object_id) + ", " + track.target + "\nvec3 track_" +
                                std::to_string(found->second) + "(float t)\n{\n";
         const auto& keys = track.keys;
         function += "   if (t <= " + floatLiteral(keys.front().time) + ") return " + vec3Literal(keys.front().value) + ";\n";
         for (std::size_t i = 1; i < keys.size(); ++i)
         {
            const auto& from = keys[i - 1];
            const auto& to = keys[i];
            std::string value;
            const auto fraction = "(t - " + floatLiteral(from.time) + ") / " + floatLiteral(std::max(to.time - from.time, 1e-6f));
            switch (track.interpolation)
            {
               case Interpolation::Step:
                  value = vec3Literal(from.value);
                  break;
               case Interpolation::Linear:
                  value = "mix(" + vec3Literal(from.value) + ", " + vec3Literal(to.value) + ", " + fraction + ")";
                  break;
               case Interpolation::Smooth:
                  value = "mix(" + vec3Literal(from.value) + ", " + vec3Literal(to.value) + ", smoothstep(0.0, 1.0, " + fraction + "))";
                  break;
            }
            function += "   if (t < " + floatLiteral(to.time) + ") return " + value + ";\n";
         }
         function += "   return " + vec3Literal(keys.back().value) + ";\n}\n\n";
         _animation_functions += function;
         _animation_globals += "vec3 " + name + ";\n";
         _animate_tracks += "   " + name + " = track_" + std::to_string(found->second) + "(t);\n";
      }
      return name;
   }

   /// \brief true when animated code moves the object's transform.
   bool transformAnimated(const SceneObject& object) const
   {
      if (_animation == nullptr)
      {
         return false;
      }
      for (const auto* target : {"position", "rotation", "scale"})
      {
         if (_track_of.count({object.id, target}) != 0)
         {
            return true;
         }
      }
      return false;
   }

   /// \brief in animated code: the global matrix from the object's parent space to its own space.
   std::string animatedInverse(const SceneObject& object)
   {
      const auto name = "anim_inverse_" + std::to_string(object.id);
      if (_declared_matrices.insert(object.id).second)
      {
         const auto& transform = object.transform;
         const auto position = trackValue(object.id, "position").value_or(vec3Literal(transform.position));
         const auto rotation = trackValue(object.id, "rotation").value_or(vec3Literal(transform.rotation_degrees));
         const auto scale = trackValue(object.id, "scale").value_or(vec3Literal(transform.scale));
         _animation_globals += "mat4 " + name + ";\n";
         _animate_derived += "   " + name + " = inverseTransform(" + position + ", " + rotation + ", " + scale + ");\n";
      }
      return name;
   }

   /// \brief in animated code with pose tracks on this object: makes animateScene() pose the skeleton and write its
   /// links over the baked ones from first on, in the order skeleton::links has them.
   void animatePose(const std::vector<SkeletonBall>& balls, int object_id, std::size_t first)
   {
      if (_animation == nullptr)
      {
         return;
      }
      std::vector<std::optional<std::string>> rotations;
      auto any = false;
      for (std::size_t i = 0; i < balls.size(); ++i)
      {
         rotations.push_back(trackValue(object_id, "pose." + std::to_string(i)));
         any = any || rotations.back().has_value();
      }
      if (!any)
      {
         return;
      }
      _animated_point_lists = true;
      std::string code = "   // pose of object " + std::to_string(object_id) + "\n   {\n";
      for (std::size_t i = 0; i < balls.size(); ++i)
      {
         const auto index = std::to_string(i);
         const SkeletonBall& ball = balls[i];
         const auto turned = rotations[i] || (ball.rotation_degrees != glm::vec3(0.0f));
         const auto joint = turned ? ("jointRotation(" + rotations[i].value_or(vec3Literal(ball.rotation_degrees)) + ")") : std::string();
         const int parent = ball.parent;
         if ((parent < 0) || (parent >= static_cast<int>(i)))
         {
            code += "      mat3 m" + index + " = " + (turned ? joint : std::string("mat3(1.0)")) + ";\n";
            code += "      vec3 p" + index + " = " + vec3Literal(ball.position) + ";\n";
            continue;
         }
         const auto above = std::to_string(parent);
         code += "      mat3 m" + index + " = m" + above + (turned ? (" * " + joint) : std::string()) + ";\n";
         code += "      vec3 p" + index + " = p" + above + " + m" + above + " * " +
                 vec3Literal(ball.position - balls[static_cast<std::size_t>(parent)].position) + ";\n";
      }
      const auto pairs = skeleton::linkBalls(balls);
      for (std::size_t k = 0; k < pairs.size(); ++k)
      {
         const auto a = std::to_string(pairs[k].first);
         const auto b = std::to_string(pairs[k].second);
         code += "      poseLink(" + std::to_string(first + 1 + values_per_link * k) + ", p" + a + ", " +
                 floatLiteral(balls[static_cast<std::size_t>(pairs[k].first)].radius) + ", p" + b + ", " +
                 floatLiteral(balls[static_cast<std::size_t>(pairs[k].second)].radius) + ");\n";
      }
      _animate_derived += code + "   }\n";
   }

   /// \brief animated code: the helpers, the globals the scene reads and animateScene(t), which sets them for a scene
   /// time; empty in other code.
   std::string animationCode() const
   {
      if (_animation == nullptr)
      {
         return {};
      }
      std::string code = animation_helper_code;
      if (_animated_point_lists)
      {
         code += pose_link_code;
      }
      code += _animation_functions + _animation_globals + "\n";
      // the lights are declared later, so animateScene() reaches them through a prototype
      code += _animated_lights ? "void animateLights();\n\n" : "";
      code += "void animateScene(float t)\n{\n" + _animate_tracks + _animate_derived + (_animated_lights ? "   animateLights();\n" : "") +
              "}\n\n";
      return code;
   }

   /// \brief a mat4 GLSL literal.
   static std::string mat4Literal(const glm::mat4& matrix)
   {
      std::vector<std::string> entries;
      for (auto column = 0; column < 4; ++column)
      {
         for (auto row = 0; row < 4; ++row)
         {
            entries.push_back(floatLiteral(matrix[column][row]));
         }
      }
      return "mat4(" + joined(entries) + ")";
   }

   /// \brief returns the expression for the object's local point, given the parent-space point p.
   std::string localPoint(const SceneObject& object)
   {
      if (transformAnimated(object))
      {
         return "(" + animatedInverse(object) + " * vec4(p, 1.0)).xyz";
      }
      return transformedPoint(glm::inverse(object.transform.toParent()), "p");
   }

   /// \brief stores an affine matrix in the live buffer and returns its GLSL expression.
   std::string liveMatrix(const glm::mat4& inverse)
   {
      const auto first = _parameters.size();
      for (auto column = 0; column < 4; ++column)
      {
         for (auto row = 0; row < 4; ++row)
         {
            _parameters.push_back(inverse[column][row]);
         }
      }
      return "parameterMatrix(" + slotIndex(first) + ")";
   }

   std::string transformedPoint(const glm::mat4& inverse, const std::string& point)
   {
      if (_binding == ParameterBinding::Live)
      {
         return "(" + liveMatrix(inverse) + " * vec4(" + point + ", 1.0)).xyz";
      }

      // baked code is read by people, so the common cases stay short
      const auto linear = glm::mat3(inverse);
      const auto offset = glm::vec3(inverse[3]);
      if (linear == glm::mat3(1.0f))
      {
         return (offset == glm::vec3(0.0f)) ? point : (point + " - " + vector3(-offset));
      }
      std::vector<std::string> entries;
      for (auto column = 0; column < 3; ++column)
      {
         for (auto row = 0; row < 3; ++row)
         {
            entries.push_back(floatLiteral(linear[column][row]));
         }
      }
      return "mat3(" + joined(entries) + ") * " + point + " + " + vector3(offset);
   }

   /// \brief returns the factor that corrects the distance for the object's scale; nothing when baked and unscaled.
   std::optional<std::string> scaleFactor(const SceneObject& object)
   {
      if (const auto animated = trackValue(object.id, "scale"))
      {
         const auto name = "anim_scale_" + std::to_string(object.id);
         if (_declared_scales.insert(object.id).second)
         {
            _animation_globals += "float " + name + ";\n";
            _animate_derived +=
               "   " + name + " = min(abs(" + *animated + ".x), min(abs(" + *animated + ".y), abs(" + *animated + ".z)));\n";
         }
         return name;
      }
      const auto& transform = object.transform;
      const auto scale = glm::abs(transform.scale);
      const auto factor = std::min(scale.x, std::min(scale.y, scale.z));
      if ((_binding == ParameterBinding::Baked) && (factor == 1.0f))
      {
         return std::nullopt;
      }
      return number(factor);
   }

   /// \brief returns the expressions that skip a member while the point is far from its box, or nothing.
   /// Union and subtract give exactly d when the skipped value exceeds |d| plus the blend radius; intersect gets the box
   /// distance, a lower bound that stays above every surface. The pull of modifiers above keeps both away from zero.
   std::optional<std::pair<std::string, std::string>>
   skipExpressions(const SceneObject& child, const NodeType& operation, const CullContext& context)
   {
      if ((_bounds == nullptr) || (_bounds->find(child.id) == _bounds->end()))
      {
         return std::nullopt;
      }
      const auto box = skipBox(child, operation, context);
      if (!box)
      {
         return std::nullopt;
      }
      const auto box_lo = vector3({(*box)[0], (*box)[1], (*box)[2]});
      const auto box_hi = vector3({(*box)[3], (*box)[4], (*box)[5]});
      const auto to_group_units = number((*box)[6]);
      const auto margin = number((*box)[7]);
      return std::make_pair("boxDistance(world_point, " + box_lo + ", " + box_hi + ") * " + to_group_units, margin);
   }

   /// \brief returns a member's box (lo, hi), the factor to the group's units and the margin, or nothing when it is
   /// never skipped. A member without a measured box gets one that holds everything, so live code keeps its structure
   /// while boxes come and go.
   std::optional<std::array<float, 8>> skipBox(const SceneObject& child, const NodeType& operation, const CullContext& context) const
   {
      if ((_bounds == nullptr) || !context.allowed)
      {
         return std::nullopt;
      }
      const auto [lo, hi] = paddedBox(child.id).value_or(std::make_pair(glm::vec3(-large_literal), glm::vec3(large_literal)));
      return std::array<float, 8>{
         lo.x, lo.y, lo.z, hi.x, hi.y, hi.z, 1.0f / context.stretch, largestLength(operation, child.operation) + context.pull
      };
   }

   /// \brief returns the object's measured box with some room around it, or nothing when it has none.
   std::optional<std::pair<glm::vec3, glm::vec3>> paddedBox(int id) const
   {
      const auto found = (_bounds != nullptr) ? _bounds->find(id) : ObjectBoundsMap::const_iterator{};
      if ((_bounds == nullptr) || (found == _bounds->end()))
      {
         return std::nullopt;
      }
      const auto padding = bounds_padding_fraction * glm::length(found->second.max - found->second.min) + bounds_padding_mm;
      return std::make_pair(found->second.min - glm::vec3(padding), found->second.max + glm::vec3(padding));
   }

   /// \brief returns the expression of the distance from the world point to a box, in the units of the group the
   /// context belongs to: a lower bound on the distance to anything inside the box.
   std::string boxDistanceExpression(const glm::vec3& lo, const glm::vec3& hi, const CullContext& context)
   {
      return "boxDistance(world_point, " + vector3(lo) + ", " + vector3(hi) + ") * " + number(1.0f / context.stretch);
   }

   /// \brief returns the expression of the distance to an object's measured box, which its distance should not go
   /// below, or nothing. Modifiers like Twist and Taper shrink the distance so rays never skip the surface; far from the
   /// object that leaves it far below the real one (Twist never reports more than about its height over its angle),
   /// which slows rays down and darkens soft shadows. Outside the box, the box distance is a closer lower bound.
   std::optional<std::string> boxFloor(
      const SceneObject& object,
      const std::vector<std::pair<const NodeType*, const NodeInstance*>>& modifiers,
      const CullContext& context
   )
   {
      const auto shrinks = std::ranges::any_of(modifiers, [](const auto& modifier) { return modifier.first->has_adjust; });
      // table code keeps its structure while boxes come and go, so it has the floor before any box is measured
      if (!shrinks || ((_bounds == nullptr) && !_tables) || !context.allowed)
      {
         return std::nullopt;
      }
      const auto box = paddedBox(object.id);
      if (!box && (_binding == ParameterBinding::Baked))
      {
         return std::nullopt;
      }
      // as with skipping, live code keeps its structure: without a box the floor is zero everywhere
      const auto [lo, hi] = box.value_or(std::make_pair(glm::vec3(-large_literal), glm::vec3(large_literal)));
      return boxDistanceExpression(lo, hi, context);
   }

   /// \brief returns the statement that keeps a distance at or above the box floor; inside the object the distance is
   /// below zero and the box distance zero, so it stays as it is.
   static std::string raiseToFloor(const std::string& field, const std::string& floor)
   {
      return "   " + field + " = (" + field + " < 0.0) ? " + field + " : max(" + field + ", " + floor + ");\n";
   }

   /// \brief returns how members of a group may be skipped, given how the group's parent allows it.
   CullContext memberContext(
      const SceneObject& group,
      const std::vector<std::pair<const NodeType*, const NodeInstance*>>& modifiers,
      const CullContext& parent
   ) const
   {
      const auto scale = glm::abs(group.transform.scale);
      const auto smallest = std::max(std::min({scale.x, scale.y, scale.z}), std::numeric_limits<float>::min());
      CullContext context;
      context.allowed = parent.allowed;
      context.stretch = parent.stretch * std::max({scale.x, scale.y, scale.z});
      context.pull = parent.pull / smallest;
      for (const auto& [type, instance] : modifiers)
      {
         context.allowed = context.allowed && !type->has_warp;
         if (type->has_adjust)
         {
            context.pull += largestLength(*type, *instance);
         }
      }
      return context;
   }

   /// \brief collects the visible children of a group that are not left out, emitting their functions on the way.
   std::vector<GroupMember> emitMembers(const SceneObject& group, const CullContext& context)
   {
      std::vector<GroupMember> members;
      for (const auto& child : group.children)
      {
         // lights only shine: they do not take part in the combination
         if (!child.visible || (child.kind == SceneObject::Kind::Light))
         {
            continue;
         }
         // the base's operation is never used, so only later children need a valid one
         const NodeType* operation_type = nullptr;
         if (!members.empty())
         {
            operation_type = resolve(child, child.operation, NodeKind::Operation);
            if (operation_type == nullptr)
            {
               continue;
            }
         }
         const bool leaf = (child.kind == SceneObject::Kind::Shape) || (child.kind == SceneObject::Kind::Volume);
         const bool distance_only =
            leaf && operation_type != nullptr && !operation_type->has_weight && operation_type->mode != BooleanMode::Union;
         auto call = emitObject(child, context, distance_only);
         if (!call)
         {
            continue;
         }
         GroupMember member;
         member.id = child.id;
         member.call = std::move(*call);
         member.distance_only = distance_only;
         if ((operation_type != nullptr) && _tables)
         {
            member.operation_base = _parameters.size();
            _template_base = member.operation_base;
            member.operation = makeCall(*operation_type, child.operation);
            _template_base.reset();
            member.operation_kind = operationTemplate(member.operation);
            member.box = skipBox(child, *operation_type, context);
         }
         else if (operation_type != nullptr)
         {
            member.operation = makeCall(*operation_type, child.operation, child.id, "operation");
            if (const auto skip = skipExpressions(child, *operation_type, context))
            {
               std::tie(member.skip_distance, member.skip_margin) = *skip;
            }
         }
         members.push_back(std::move(member));
      }
      return members;
   }

   /// \brief returns the statements that fold a group's members into d; while surface_tracking is set they also fold
   /// the members' shape records (see surface_tracking_code) and leave the group's pick id in surface_id.
   std::string groupBody(const std::vector<GroupMember>& members, const std::string& point) const
   {
      auto body = "   int first = surface_slot_count;\n   surface_id = -1.0;\n   float d = " + members.front().call.at(point) +
                  ";\n   float id = surface_id;\n";
      for (auto i = 1u; i < members.size(); ++i)
      {
         const auto child = std::to_string(members[i].id);
         const auto& member = members[i];
         const auto& operation = member.operation;
         const auto combine = entryFunctionName(*operation.type, "combine");
         const auto operand = "c" + child;
         const auto start = "start" + child;

         // A sharp cut or intersection keeps the existing look. A leaf has a fixed pick id, so its record is dropped.
         std::string tracking;
         if (member.distance_only)
         {
            tracking = "surface_slot_count = " + start + ";\n      if (abs(" + operand + ") < abs(d)) id = " + child + ".0;";
         }
         else
         {
            std::string weight;
            if (operation.type->has_weight)
            {
               weight = entryFunctionName(*operation.type, "weight") + "(d, " + operand + operation.arguments + ")";
            }
            else if (operation.type->mode == BooleanMode::Union)
            {
               weight = "((" + operand + " < d) ? 1.0 : 0.0)";
            }
            else
            {
               // cut faces keep the look of the shape being cut
               weight = "0.0";
            }
            tracking = "id = trackMember(first, " + start + ", d, " + operand + ", " + weight + ", id);";
         }
         const auto evaluate = "int " + start + " = surface_slot_count;\n      " + operand + " = " + member.call.at(point) +
                               ";\n      if (surface_tracking)\n      {\n         " + tracking + "\n      }\n";
         if (member.skip_distance.empty())
         {
            body += "   float " + operand + ";\n   {\n      " + evaluate + "   }\n";
         }
         else
         {
            // far from the box the box distance stands in, and the look and id of what is there already stay
            body += "   float " + operand + " = " + member.skip_distance + ";\n   if (" + operand + " <= abs(d) + " + member.skip_margin +
                    ")\n   {\n      " + evaluate + "   }\n";
         }
         body += "   d = " + combine + "(d, " + operand + operation.arguments + ");\n";
      }
      return body + "   surface_id = id;\n";
   }

   /// \brief live code: the statements of a group template that fold its members into d, read from its member table
   /// (see writeMemberTable). @NEXT@ stands for the depth of the members, filled in per copy of the template.
   /// The first member is evaluated in the loop as well: every call site of member_@NEXT@ inlines all the templates
   /// below it, and a second one doubles the scene code at every depth (WebGL 2 compilers give up on it).
   static std::string groupLoop(const std::string& point)
   {
      return "   int count = int(P[b]);\n"
             "   if (count == 0)\n"
             "   {\n"
             "      surface_id = -1.0;\n"
             "      return " +
             std::string(empty_distance) +
             ";\n"
             "   }\n"
             "   int table = int(P[b + 1]) / 4;\n"
             "   int first = surface_slot_count;\n"
             "   surface_id = -1.0;\n"
             "   float d = 0.0;\n"
             "   float id = -1.0;\n"
             "   for (int i = 0; i < count; i++)\n"
             "   {\n"
             "      int m = table + 4 * i;\n"
             "      vec4 r1 = PV[m + 1];\n"
             "      int flags = int(r1.w);\n"
             "      float c = 0.0;\n"
             "      bool evaluate = true;\n"
             "      // far from the box the box distance stands in, and the look and id of what is there already stay\n"
             "      if ((i > 0) && ((flags & 1) != 0))\n"
             "      {\n"
             "         vec4 lo = PV[m + 2];\n"
             "         vec4 hi = PV[m + 3];\n"
             "         c = boxDistance(world_point, lo.xyz, hi.xyz) * lo.w;\n"
             "         evaluate = (c <= abs(d) + hi.w);\n"
             "      }\n"
             "      if (evaluate)\n"
             "      {\n"
             "         vec4 r0 = PV[m];\n"
             "         int start = surface_slot_count;\n"
             "         c = member_@NEXT@(int(r0.x), " +
             point +
             ", int(r0.y), int(r0.z), int(r0.w), int(r1.x));\n"
             "         if (i == 0)\n"
             "         {\n"
             "            id = surface_id;\n"
             "         }\n"
             "         else if (surface_tracking)\n"
             "         {\n"
             "            // a sharp cut or intersection by a shape keeps the existing look; its record is dropped\n"
             "            if ((flags & 2) != 0)\n"
             "            {\n"
             "               surface_slot_count = start;\n"
             "               id = (abs(c) < abs(d)) ? r0.z : id;\n"
             "            }\n"
             "            else\n"
             "            {\n"
             "               id = trackMember(first, start, d, c, operationWeight(int(r1.y), d, c, int(r1.z)), id);\n"
             "            }\n"
             "         }\n"
             "      }\n"
             "      d = (i == 0) ? c : operationCombine(int(r1.y), d, c, int(r1.z));\n"
             "   }\n"
             "   surface_id = id;\n";
   }

   /// \brief live code: appends a group's member table to P[] and points the group's first two values at it. Per member
   /// (member_values numbers): its template, where its values start, its id, its look template and where that reads,
   /// its operation template and where that reads, flags (1: skipped far from its box, 2: a cut that keeps the look),
   /// the box's low corner, the factor to the group's units, the box's high corner and the margin. Template numbers are
   /// filled in by build().
   void writeMemberTable(std::size_t group_base, const std::vector<GroupMember>& members)
   {
      // the table is read four numbers at a time (PV[]), so it starts at a multiple of four
      _parameters.resize((_parameters.size() + 3) / 4 * 4, 0.0f);
      const auto table = _parameters.size();
      for (const auto& member : members)
      {
         const auto at = _parameters.size();
         _parameters.resize(at + member_values, 0.0f);
         const auto kind = [&](std::size_t slot, const std::string& name)
         {
            _parameters[slot] = -1.0f;
            if (!name.empty())
            {
               _kind_fixups.emplace_back(slot, name);
            }
         };
         kind(at, member.call.kind);
         _parameters[at + 1] = static_cast<float>(member.call.base);
         _parameters[at + 2] = static_cast<float>(member.id);
         kind(at + 3, member.call.look);
         _parameters[at + 4] = static_cast<float>(member.call.look_base);
         kind(at + 5, member.operation_kind);
         _parameters[at + 6] = static_cast<float>(member.operation_base);
         _parameters[at + 7] = static_cast<float>((member.box ? 1 : 0) + (member.distance_only ? 2 : 0));
         if (member.box)
         {
            const auto& box = *member.box;  // lo, hi, to group units, margin
            const std::array<float, 8> values{box[0], box[1], box[2], box[6], box[3], box[4], box[5], box[7]};
            std::copy(values.begin(), values.end(), _parameters.begin() + static_cast<std::ptrdiff_t>(at + 8));
         }
      }
      _parameters[group_base] = static_cast<float>(members.size());
      _parameters[group_base + 1] = static_cast<float>(table);
   }

   /// \brief live code: registers how an operation combines a member and weighs its look, with its values read from
   /// P[] relative to b (the call's arguments were written that way); returns the template's name.
   std::string operationTemplate(const NodeCall& operation)
   {
      const auto combine = entryFunctionName(*operation.type, "combine") + "(a, c" + operation.arguments + ")";
      std::string weight = "0.0";  // cut faces keep the look of the shape being cut
      if (operation.type->has_weight)
      {
         weight = entryFunctionName(*operation.type, "weight") + "(a, c" + operation.arguments + ")";
      }
      else if (operation.type->mode == BooleanMode::Union)
      {
         weight = "((c < a) ? 1.0 : 0.0)";
      }
      const auto name = templateName("operation_", combine + " " + weight);
      _operations.try_emplace(name, combine, weight);
      return name;
   }

   /// \brief marks a template's number in code; build() replaces the mark once all templates are known.
   static std::string kindPlaceholder(const std::string& name)
   {
      return "@K:" + name + "@";
   }

   /// \brief writes the statements that move a point down a modifier stack.
   /// \return levels[n] is the top point, levels[i] the point after call i warped it; adjusts see the point before their warp
   std::vector<std::string> warpChain(
      const std::vector<NodeCall>& calls,
      const char* warp,
      const char* point_type,
      const std::string& top,
      std::string& statements,
      const std::string& prefix = "q"
   ) const
   {
      const auto count = calls.size();
      std::vector<std::string> levels(count + 1);
      levels[count] = prefix + std::to_string(count);
      statements += "   " + std::string(point_type) + " " + levels[count] + " = " + top + ";\n";
      for (auto i = count; i-- > 0;)
      {
         const auto warps = (std::string(warp) == "warp") ? calls[i].type->has_warp : calls[i].type->has_warp2d;
         if (!warps)
         {
            levels[i] = levels[i + 1];
            continue;
         }
         levels[i] = prefix + std::to_string(i);
         statements += "   " + std::string(point_type) + " " + levels[i] + " = " + entryFunctionName(*calls[i].type, warp) + "(" +
                       levels[i + 1] + calls[i].arguments + ");\n";
      }
      return levels;
   }

   /// \brief writes the statements that warp the point p in the parent's space, before the object's transform, and
   /// leave the result in p. Each warp sees the point mirrored onto the positive side of every parent axis the object's
   /// pivot lies below, and the result is mirrored back, so a Mirror copies the object to the other side of the parent's
   /// axis whichever side it was placed on.
   /// \return the points before and after each warp, as warpChain returns them
   std::vector<std::string> parentWarps(const SceneObject& object, const std::vector<NodeCall>& calls, std::string& statements)
   {
      if (calls.empty())
      {
         return {"p"};
      }
      const auto& position = object.transform.position;
      std::string side;
      if (_binding == ParameterBinding::Live)
      {
         side = "(step(0.0, " + vector3(position) + ") * 2.0 - 1.0)";
      }
      else if (const auto animated = trackValue(object.id, "position"))
      {
         side = "(step(0.0, " + *animated + ") * 2.0 - 1.0)";
      }
      else if (glm::any(glm::lessThan(position, glm::vec3(0.0f))))
      {
         side = vector3(glm::vec3(position.x < 0.0f ? -1.0f : 1.0f, position.y < 0.0f ? -1.0f : 1.0f, position.z < 0.0f ? -1.0f : 1.0f));
      }
      if (side.empty())
      {
         const auto levels = warpChain(calls, "warp", "vec3", "p", statements, "r");
         statements += "   p = " + levels[0] + ";\n";
         return levels;
      }
      statements += "   vec3 side = " + side + ";\n";
      const auto levels = warpChain(calls, "warp", "vec3", "side * p", statements, "r");
      statements += "   p = side * " + levels[0] + ";\n";
      return levels;
   }

   /// \brief returns the statements that let a modifier stack change the distance in variable target.
   std::string adjustChain(
      const std::vector<NodeCall>& calls,
      const char* adjust,
      const std::vector<std::string>& levels,
      const std::string& target
   ) const
   {
      std::string statements;
      for (auto i = 0u; i < calls.size(); ++i)
      {
         const auto adjusts = (std::string(adjust) == "adjust") ? calls[i].type->has_adjust : calls[i].type->has_adjust2d;
         if (adjusts)
         {
            statements += "   " + target + " = " + entryFunctionName(*calls[i].type, adjust) + "(" + target + ", " + levels[i + 1] +
                          calls[i].arguments + ");\n";
         }
      }
      return statements;
   }

   /// \brief emits a profile shape's 2D function (profile plus the 2D modifiers below the lift) and its lift.
   /// \return the expression that evaluates the solid at the given point
   std::string emitProfile(
      const SceneObject& object,
      const NodeType& profile,
      const std::vector<NodeCall>& calls_2d,
      const NodeCall& lift,
      const std::string& point
   )
   {
      const auto profile_call = makeCall(profile, object.shape, object.id, "shape");
      std::string body;
      const auto levels = warpChain(calls_2d, "warp2d", "vec2", "p", body);
      body += "   float d = " + entryFunctionName(profile, "sdf2d") + "(" + levels[0] + profile_call.arguments + ");\n";
      body += adjustChain(calls_2d, "adjust2d", levels, "d");
      const auto profile_name = templateName("profile_", body);
      _definitions[Template::Profile].try_emplace(
         profile_name, "float " + profile_name + "(int b, vec2 p)\n{\n" + body + "   return d;\n}\n\n"
      );
      const auto lift_name = templateName("lift_", lift.type->id + " " + profile_name);
      _definitions[Template::Lift].try_emplace(lift_name, liftFunction(*lift.type, lift_name, profile_name));
      return lift_name + "(" + point + lift.arguments + ", b)";
   }

   /// \brief emits the functions of an object and of the objects below it.
   /// \return false when the object is left out (unknown node type, wrong stack); errors say why
   std::optional<ObjectCall> emitObject(const SceneObject& object, const CullContext& parent_context, bool distance_only = false)
   {
      if (object.kind == SceneObject::Kind::Light)
      {
         return std::nullopt;  // lights are collected before the objects are emitted
      }
      std::string volume_name;
      if (object.kind == SceneObject::Kind::Volume)
      {
         volume_name = volumeSampler(object);
         if (volume_name.empty())
         {
            return std::nullopt;
         }
      }
      const auto problem = stackProblem(object, _library);
      if (!problem.empty())
      {
         addError(object, problem);
         return std::nullopt;
      }

      std::vector<std::pair<const NodeType*, const NodeInstance*>> modifiers;
      for (const auto& modifier : object.modifiers)
      {
         if (!modifier.enabled)
         {
            continue;
         }
         const auto* type = resolve(object, modifier, NodeKind::Modifier);
         if (type == nullptr)
         {
            return std::nullopt;
         }
         modifiers.emplace_back(type, &modifier);
      }

      const auto is_volume = (object.kind == SceneObject::Kind::Volume);
      const auto is_shape = (object.kind == SceneObject::Kind::Shape) || is_volume;
      const NodeType* shape_type = nullptr;
      std::vector<GroupMember> members;
      if (is_shape && !is_volume)
      {
         shape_type = resolve(object, object.shape, NodeKind::Primitive);
         if (shape_type == nullptr)
         {
            return std::nullopt;
         }
      }
      // material layers in object space see the world point through the placements alone, no modifier warps
      const auto world_to_parent = _world_to_parent;
      const auto world_to_object = glm::inverse(object.transform.toParent()) * world_to_parent;
      // in animated code a moving object, or one inside a moving group, gets its matrix while the scene plays
      const auto world_to_parent_code = _world_to_parent_code;
      std::string world_to_object_code;
      if (transformAnimated(object))
      {
         world_to_object_code = animatedInverse(object);
         if (!world_to_parent_code.empty())
         {
            world_to_object_code += " * " + world_to_parent_code;
         }
         else if (world_to_parent != glm::mat4(1.0f))
         {
            world_to_object_code += " * " + mat4Literal(world_to_parent);
         }
      }
      else if (!world_to_parent_code.empty())
      {
         world_to_object_code = mat4Literal(glm::inverse(object.transform.toParent())) + " * " + world_to_parent_code;
      }
      const auto live = (_binding == ParameterBinding::Live);
      if (!is_shape)
      {
         _world_to_parent = world_to_object;
         _world_to_parent_code = world_to_object_code.empty() ? std::string() : ("(" + world_to_object_code + ")");
         _deepest_group = std::max(_deepest_group, _depth);
         ++_depth;
         members = emitMembers(object, memberContext(object, modifiers, parent_context));
         --_depth;
         _world_to_parent = world_to_parent;
         _world_to_parent_code = world_to_parent_code;
      }

      const auto name = std::to_string(object.id);
      if (!is_shape && members.empty() && !_tables)
      {
         _objects_code += "float obj_" + name + "(vec3 p)\n{\n   return " + empty_distance + ";\n}\n\n";
         return ObjectCall{"obj_" + name, ""};
      }

      // a profile's stack splits at its lift: 2D modifiers below it, 3D ones above
      const auto is_profile = is_shape && !is_volume && (shape_type->kind == NodeKind::Profile);
      std::vector<NodeCall> calls_2d;
      std::vector<NodeCall> calls;
      std::vector<NodeCall> parent_calls;
      std::optional<NodeCall> lift;
      // an object's values start at b in P[] and a shape's id is an argument, so objects built alike share one function;
      // in live code a group starts with the number of its members and where its member table starts
      const auto first = _parameters.size();
      if (live && (is_shape || _tables))
      {
         _template_base = first;
      }
      if (_tables && !is_shape)
      {
         _parameters.insert(_parameters.end(), {0.0f, 0.0f});
      }
      for (const auto& [type, instance] : modifiers)
      {
         const auto modifier_index = static_cast<std::size_t>(instance - object.modifiers.data());
         auto call = makeCall(*type, *instance, object.id, "modifier." + std::to_string(modifier_index));
         if (type->parent_space)
         {
            parent_calls.push_back(std::move(call));
         }
         else if (is_profile && !lift && type->isLift())
         {
            lift = std::move(call);
         }
         else
         {
            ((is_profile && !lift) ? calls_2d : calls).push_back(std::move(call));
         }
      }

      std::string points;
      const auto parent_levels = parentWarps(object, parent_calls, points);
      const auto levels = warpChain(calls, "warp", "vec3", localPoint(object), points);

      std::string body;
      if (is_shape)
      {
         std::string evaluation;
         if (is_volume)
         {
            const VoxelVolume& volume = *object.volume;
            evaluation = "sampledVolume(" + volume_name + ", " + levels[0] + ", " + vector3(volume.origin) + ", " +
                         vector3(glm::vec3(volume.size)) + ", " + number(volume.cell_size) + ")";
         }
         else if (is_profile)
         {
            evaluation = emitProfile(object, *shape_type, calls_2d, *lift, levels[0]);
         }
         else
         {
            evaluation = entryFunctionName(*shape_type, "sdf") + "(" + levels[0] +
                         makeCall(*shape_type, object.shape, object.id, "shape").arguments + ")";
         }
         body = (costLive() ? costPartStart("id") : std::string()) + "   float d = " + evaluation + ";\n";
         if (!distance_only)
         {
            body += "   if (surface_tracking) trackShape(id, look, look_base, " + levels[0] + ", d);\n";
         }
      }
      else
      {
         body = _tables ? groupLoop(levels[0]) : groupBody(members, levels[0]);
      }

      body += adjustChain(calls, "adjust", levels, "d");
      if (const auto factor = scaleFactor(object))
      {
         body += "   d *= " + *factor + ";\n";
      }
      body += adjustChain(parent_calls, "adjust", parent_levels, "d");
      if (const auto floor = boxFloor(object, modifiers, parent_context))
      {
         body += raiseToFloor("d", *floor);
      }
      if (!is_shape && !_tables)
      {
         _objects_code += "float obj_" + name + "(vec3 p)\n{\n" + points + body + "   return d;\n}\n\n";
         return ObjectCall{"obj_" + name, ""};
      }
      if (is_shape && costLive())
      {
         body += costPartEnd("id");
      }
      _template_base.reset();
      if (!is_shape)
      {
         // one copy per nesting depth, as GLSL has no recursion: members are computed by member_<depth + 1>
         const auto group_name = templateName("group_", points + body);
         _group_templates.try_emplace(
            group_name, "float " + group_name + "_@DEPTH@(vec3 p, int b)\n{\n" + points + body + "   return d;\n}\n\n"
         );
         writeMemberTable(first, members);
         return ObjectCall{group_name + "_0", ", " + std::to_string(first), group_name, first};
      }
      const auto shape_name = templateName("shape_", points + body);
      _definitions[Template::Shape].try_emplace(
         shape_name, "float " + shape_name + "(vec3 p, int b, int id, int look, int look_base)\n{\n" + points + body + "   return d;\n}\n\n"
      );
      ObjectCall call{shape_name, "", shape_name, live ? first : 0};
      if (!distance_only)
      {
         std::tie(call.look, call.look_base) = emitLook(object, world_to_object, world_to_object_code, is_volume);
      }
      call.arguments = ", " + std::to_string(call.base) + ", " + name + ", " + (call.look.empty() ? "-1" : kindPlaceholder(call.look)) +
                       ", " + std::to_string(call.look_base);
      return call;
   }

   /// \brief adds the functions of a new standard shape (box, sphere, ...) as the editor creates
   /// it, so creating the first one only changes values and does not build a new program.
   void emitStandardShapes()
   {
      const auto* join = _library.find("union");
      if (join == nullptr)
      {
         return;
      }
      Scene scratch;
      for (const auto* type : _library.ofKind(NodeKind::Primitive))
      {
         if (type->category == standard_category)
         {
            emitObject(scratch.makeShape(*type, *join), CullContext{});
         }
      }
   }

   /// \brief emits the look function of a shape, shared with the shapes whose looks differ only in their values.
   /// \return the look template and where the shape's values for it start in P[]
   std::pair<std::string, std::size_t>
   emitLook(const SceneObject& object, const glm::mat4& world_to_object, const std::string& world_to_object_code, bool is_volume)
   {
      const auto first = _parameters.size();
      if (_binding == ParameterBinding::Live)
      {
         _template_base = first;
      }
      const auto body = lookStatements(object, "q", world_to_object, world_to_object_code) +
                        (is_volume ? surfaceColorStatements(object, "q") : std::string());
      _template_base.reset();
      const auto name = templateName("look_", body);
      _definitions[Template::Look].try_emplace(
         name, "Look " + name + "(vec3 q, float shape_d, int b)\n{\n" + body + "   return look;\n}\n\n"
      );
      // shadow rays ask see-through looks for their transmission alone; opaque ones are left out of that
      const auto see_through = std::any_of(
         object.material.begin(),
         object.material.end(),
         [&](const MaterialLayer& layer)
         {
            const auto* type = layer.look.enabled ? _library.find(layer.look.type_id) : nullptr;
            return (type != nullptr) && canBeSeeThrough(*type);
         }
      );
      if (see_through)
      {
         _definitions[Template::Transmission].try_emplace(
            name, "float transmission_" + name + "(vec3 q, float shape_d, int b)\n{\n" + body + "   return look.transmission;\n}\n\n"
         );
      }
      return {name, (_binding == ParameterBinding::Live) ? first : 0};
   }

   /// \brief declares the 3D texture a sculpted object reads and returns its name; empty (with an error) when it cannot be
   /// read here. Texture units are handed out in the order the objects are emitted (see GeneratedScene::volumes).
   std::string volumeSampler(const SceneObject& object)
   {
      if (!object.volume || object.volume->bricks.empty())
      {
         addError(object, "the sculpted object has no volume");
         return {};
      }
      if (_volume_ids.size() + _surface_colors.size() >= static_cast<std::size_t>(max_volume_textures))
      {
         addError(object, "at most " + std::to_string(max_volume_textures) + " sculpted objects can be shown at once");
         return {};
      }
      if (_volume_ids.empty())
      {
         _volume_declarations += sampled_volume_code;
      }
      const auto name = "volume_" + std::to_string(object.id);
      _volume_declarations += "layout(binding = " + std::to_string(first_volume_texture_unit + static_cast<int>(_volume_ids.size())) +
                              ") uniform sampler3D " + name + ";\n\n";
      _volume_ids.push_back(object.id);
      _volumes.push_back(object.volume);
      return name;
   }

   /// \brief for a voxel object with paint or a mask: declares its colour texture and returns the GLSL statements that tint `look`
   /// with it; nothing otherwise.
   std::string surfaceColorStatements(const SceneObject& object, const std::string& point)
   {
      const VoxelVolume& volume = *object.volume;
      const bool masked = object.sculpt_mask.matches(volume) && !object.sculpt_mask.empty();
      const bool painted = object.sculpt_paint.matches(volume) && !object.sculpt_paint.empty();
      if (!masked && !painted)
      {
         return {};
      }
      const int index = static_cast<int>(_surface_colors.size());
      if (static_cast<int>(_volume_ids.size()) + index >= max_volume_textures)
      {
         addError(object, "the paint and mask are not shown: too many sculpted objects in the scene");
         return {};
      }
      const auto name = "colors_" + std::to_string(object.id);
      _volume_declarations += "layout(binding = " + std::to_string(surfaceColorTextureUnit(index)) + ") uniform sampler3D " + name + ";\n";
      _surface_colors.push_back(
         {object.id,
          object.volume,
          masked ? object.sculpt_mask : SparseGrid<std::uint8_t>{},
          painted ? object.sculpt_paint : SparseGrid<std::uint32_t>{}}
      );
      const std::string coordinate =
         "((" + point + " - " + vector3(volume.origin) + ") / " + number(volume.cell_size) + " + 0.5) / " + vector3(glm::vec3(volume.size));
      return "   vec4 tint = texture(" + name + ", " + coordinate + ");\n   look.color = look.color * (1.0 - tint.a) + tint.rgb;\n";
   }

   /// \brief GLSL statements that leave the shape's look in `look`, from its material layers bottom to top.
   /// The object, follow-modifiers and world infos differ only in their local point; each is declared when a layer uses it.
   std::string lookStatements(
      const SceneObject& object,
      const std::string& warped_point,
      const glm::mat4& world_to_object,
      const std::string& world_to_object_code
   )
   {
      std::string infos;
      std::set<MaterialSpace> declared;
      const auto info = [&](MaterialSpace space) -> std::string
      {
         // follow-modifiers keeps the plain name, so the code of scenes from before the setting stays as it was
         const std::string name = (space == MaterialSpace::FollowModifiers) ? "info" : (std::string(materialSpaceName(space)) + "_info");
         if (declared.insert(space).second)
         {
            std::string point = warped_point;
            if ((space == MaterialSpace::Object) && !world_to_object_code.empty())
            {
               point = "(" + world_to_object_code + " * vec4(surface_world, 1.0)).xyz";
            }
            else if (space == MaterialSpace::Object)
            {
               point = transformedPoint(world_to_object, "surface_world");
            }
            else if (space == MaterialSpace::World)
            {
               point = "surface_world";
            }
            infos += "   SurfaceInfo " + name + " = SurfaceInfo(surface_world, " + point + ", surface_normal);\n";
         }
         return name;
      };

      std::string base = default_look;
      std::vector<std::string> layers;
      for (std::size_t i = 0; i < object.material.size(); ++i)
      {
         const MaterialLayer& layer = object.material[i];
         if (!layer.look.enabled)
         {
            continue;
         }
         const NodeType* look_type = resolve(object, layer.look, NodeKind::Material);
         if (look_type == nullptr)
         {
            continue;
         }
         const auto layer_info = info(layer.space);
         auto look_call = entryFunctionName(*look_type, "material") + "(" + layer_info +
                          makeCall(*look_type, layer.look, object.id, "material." + std::to_string(i)).arguments + ")";
         std::string alpha;
         const auto& im = layer.image;
         if (im.bytes)
         {
            const auto slot =
               std::find_if(_images.begin(), _images.end(), [&](const auto& bytes) { return bytes == im.bytes || *bytes == *im.bytes; }) -
               _images.begin();
            if (_binding == ParameterBinding::Baked || slot >= 14)
            {
               addError(
                  object,
                  _binding == ParameterBinding::Baked ? "Image textures require live rendering"
                                                      : "Image omitted: limit of 14 distinct images reached"
               );
               // the layer looks as if its picture were blank, so a lit display stays dark instead of glowing white
               look_call = "imageLook(" + look_call + ", vec3(0.0), 0.0)";
               _images_left_out = true;
            }
            else
            {
               if (slot == static_cast<std::ptrdiff_t>(_images.size()))
               {
                  _images.push_back(im.bytes);
               }
               const auto scalar = [&](float v) { return parameterValue(amount_spec, glm::vec3(v)); };
               std::string normal = "surface_normal";
               if (layer.space != MaterialSpace::World)
               {
                  normal = "transpose(inverse(mat3(" + liveMatrix(world_to_object) + "))) * surface_normal";
               }
               const auto name = "texel_" + std::to_string(i);
               infos += "   vec4 " + name + " = mappedImage(layer_image_" + std::to_string(slot) + ", " + layer_info + ".local, " + normal +
                        ", " + std::to_string(im.projection) + ", " + scalar(im.width) + ", " + scalar(im.angle) + ", vec2(" +
                        scalar(im.x) + ", " + scalar(im.y) + "), " + (im.repeat ? "true" : "false") + ");\n";
               alpha = name + ".a * " + scalar(im.opacity);
               const bool bottom = layers.empty() && base == default_look;
               look_call = "imageLook(" + look_call + ", " + name + ".rgb, " + (bottom ? alpha : "1.0") + ")";
            }
         }
         if (layers.empty() && (base == default_look))
         {
            base = look_call;
            continue;
         }
         std::string coverage = parameterValue(amount_spec, glm::vec3(layer.amount));
         if (!alpha.empty())
         {
            coverage += " * " + alpha;
         }
         if (!layer.mask.type_id.empty())
         {
            const NodeType* mask_type = resolve(object, layer.mask, NodeKind::Mask);
            if (mask_type == nullptr)
            {
               continue;
            }
            std::string mask = entryFunctionName(*mask_type, "mask") + "(" + layer_info + makeCall(*mask_type, layer.mask).arguments + ")";
            if (layer.invert_mask)
            {
               mask = "(1.0 - " + mask + ")";
            }
            coverage = "clamp(" + mask + ", 0.0, 1.0) * " + coverage;
         }
         layers.push_back("      look = mixLooks(look, " + look_call + ", " + coverage + ");\n");
      }
      if (declared.empty())
      {
         info(MaterialSpace::FollowModifiers);
      }
      std::string code = infos;
      code += "   Look look = " + base + ";\n";
      if (!layers.empty())
      {
         code += "   if (abs(shape_d) < " + std::string(layer_reach_mm) + ")\n   {\n";
         for (const auto& layer : layers)
         {
            code += layer;
         }
         code += "   }\n";
      }
      return code;
   }

   const ParameterSpec amount_spec{.name = "amount", .type = ParameterType::Float, .unit = ParameterUnit::Scalar};

   const NodeLibrary& _library;
   ParameterBinding _binding;
   bool _tables = false;           //!< live code whose groups read their members from tables (GroupLayout::Tables)
   bool _standard_shapes = false;  //!< the code also holds the standard shapes (GroupLayout::Editing)
   const ObjectBoundsMap* _bounds = nullptr;
   const Animation* _animation = nullptr;                         //!< animated code only: the tracks that drive it
   std::map<std::pair<int, std::string>, std::size_t> _track_of;  //!< (object id, target) -> track index
   std::set<std::size_t> _declared_tracks;
   std::set<int> _declared_matrices;
   std::set<int> _declared_scales;
   std::string _animation_functions;  //!< one function per used track: its value at a scene time
   std::string _animation_globals;    //!< the values animateScene() sets and the scene reads
   std::string _animate_tracks;       //!< animateScene(): the track values first
   std::string _animate_derived;      //!< then the matrices, scales and poses built from them
   bool _animated_point_lists = false;
   bool _animated_lights = false;      //!< animated code: animateScene() calls animateLights()
   std::string _world_to_parent_code;  //!< animated code inside a moving group: _world_to_parent as GLSL, else empty
   // filled lazily while names are handed out, also from const code paths; argument order must not matter
   mutable std::map<std::string, const NodeType*> _used_types;  //!< sorted by id, so the code order depends on structure only
   mutable std::map<std::string, std::string> _tokens;          //!< node id -> identifier token in function names
   mutable std::set<std::string> _taken_tokens;
   std::string _objects_code;
   std::optional<std::size_t> _template_base;  //!< while a template is written: its first slot in P[] (see slotIndex)
   enum Template
   {
      Profile,
      Lift,
      Shape,
      Look,
      Transmission,  //!< keyed by the name of its look
      TemplateCount
   };
   std::array<std::map<std::string, std::string>, TemplateCount> _definitions;  //!< per kind, in the order they need: name -> code
   std::map<std::string, std::string> _group_templates;                         //!< live code: name -> code with @DEPTH@ and @NEXT@
   std::map<std::string, std::pair<std::string, std::string>> _operations;      //!< live code: name -> combine and weight
   std::vector<std::pair<std::size_t, std::string>> _kind_fixups;               //!< slots in P[] that hold a template's number
   int _depth = 0;                                                              //!< nesting depth of the group being emitted; the root is 0
   int _deepest_group = 0;                                                      //!< the deepest depth a group sits at
   glm::mat4 _world_to_parent{1.0f};  //!< while emitting a group's members: from the scene to the group's own space
   std::vector<float> _parameters;
   std::vector<float> _baked_points;  //!< Baked mode: the point lists, written as a constant array
   bool _uses_point_lists = false;
   bool _uses_ball_lists = false;
   std::vector<std::shared_ptr<const std::string>> _images;
   bool _images_left_out = false;  //!< an image layer was dropped, so the code still needs imageLook
   std::vector<std::string> _errors;
   std::vector<std::string> _warnings;
   std::vector<SculptSurfaceColors> _surface_colors;
   std::string _volume_declarations;  //!< the samplers of the sculpted objects, placed before the objects' functions
   std::vector<int> _volume_ids;
   std::vector<std::shared_ptr<const VoxelVolume>> _volumes;
};
}  // namespace

GeneratedScene generateSceneCode(
   const Scene& scene,
   const NodeLibrary& library,
   ParameterBinding binding,
   const ObjectBoundsMap* bounds,
   GroupLayout groups
)
{
   // With no visible geometry there is nothing to cull. Use the same source as the viewport grid.
   const auto& children = scene.root().children;
   if (bounds && std::none_of(children.begin(), children.end(), hasVisibleGeometry))
   {
      bounds = nullptr;
   }
   SceneCodeBuilder builder(library, binding, bounds, groups);
   return builder.build(scene);
}

GeneratedScene generateAnimatedSceneCode(const Scene& scene, const NodeLibrary& library, const ObjectBoundsMap* bounds)
{
   SceneCodeBuilder builder(library, ParameterBinding::Baked, bounds, GroupLayout::Unrolled, &scene.animation);
   auto result = builder.build(scene);
   for (const auto& track : scene.animation.tracks)
   {
      const SceneObject* object = scene.find(track.object_id);
      if ((object != nullptr) && (object->kind == SceneObject::Kind::Light))
      {
         result.warnings.push_back("light \"" + object->name + "\" stays where it is at the shown time: moving lights are not exported");
         break;
      }
   }
   return result;
}

GeneratedScene generateObjectCode(const Scene& scene, const NodeLibrary& library, int object_id)
{
   std::vector<const SceneObject*> path;
   if (!findPath(scene.root(), object_id, path))
   {
      auto result = generateSceneCode(Scene(), library, ParameterBinding::Live);
      result.errors.push_back("no object with id " + std::to_string(object_id));
      return result;
   }

   // the object with its subtree, inside copies of its ancestors that keep only the branch leading to it, so their
   // transforms and modifiers still place it in the world; as the only member it is the base, so its operation is unused
   auto branch = *path.back();
   branch.visible = true;
   for (auto i = path.size() - 1; i-- > 0;)
   {
      auto ancestor = withoutChildren(*path[i]);
      ancestor.children.push_back(std::move(branch));
      branch = std::move(ancestor);
   }
   Scene single;
   single.root() = std::move(branch);
   return generateSceneCode(single, library, ParameterBinding::Live, nullptr, GroupLayout::Unrolled);
}
