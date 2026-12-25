#include "core/scenecodebuilder.h"

#include "core/outlinecurve.h"
#include "core/skeleton.h"
#include "core/textoutline.h"

#include <algorithm>
#include <regex>
#include <string>
#include <vector>

namespace scenecode
{

namespace
{
constexpr std::size_t grid_entries = 2048;  // piece indices a live point list keeps room for in its grid
// a list with Bezier handles has many short pieces and keeps room for this many times as many
constexpr std::size_t handle_grid_entries_factor = 8;
// a text's grid of pieces has more cells, its letters are small next to the whole line; room is kept in steps of these
constexpr int text_grid_cells = 48;
// the most values one constant array of baked point lists holds; longer lists are split (see pointListCode)
constexpr std::size_t baked_chunk_size = 1024;
constexpr std::size_t text_piece_room = 256;
constexpr std::size_t text_entry_room = 4096;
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
}  // namespace

std::string SceneCodeBuilder::pointListCode() const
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
         reader += "   if (i < " + std::to_string(end) + ")\n   {\n      return " + name + "[clamp(i - " + std::to_string(start) + ", 0, " +
                   std::to_string(end - start - 1) + ")];\n   }\n";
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

std::string SceneCodeBuilder::pointList(const std::vector<glm::vec3>& points)
{
   constexpr int pieces_per_point = 3;  // the biarc into each point and the arc of its rounded corner
   constexpr std::size_t values_per_piece = 9;
   _uses_point_lists = true;
   const auto flat = outlinecurve::flatten(points);
   const auto count = static_cast<int>(flat.size());
   const auto live = (_binding == ParameterBinding::Live);
   auto& target = live ? _parameters : _baked_points;
   const auto first = target.size();
   const int capacity = !live ? count : (outlinecurve::hasHandles(points) ? max_list_points * outlinecurve::bezier_steps : max_list_points);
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
         target.end(), {piece.start.x, piece.start.y, piece.tangent.x, piece.tangent.y, piece.end.x, piece.end.y, bound.x, bound.y, bound.z}
      );
   }
   target.resize(grid_start, 0.0f);
   const auto entry_capacity = outlinecurve::hasHandles(points) ? handle_grid_entries_factor * grid_entries : grid_entries;
   pieceGrid(target, live ? outlinecurve::pieceGrid(pieces, grid_cells) : outlinecurve::PieceGrid{}, live, entry_capacity);
   return live ? slotIndex(first) : std::to_string(first);
}

std::string SceneCodeBuilder::textList(const std::string& text, float spacing, int alignment)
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
         target.end(), {piece.start.x, piece.start.y, piece.tangent.x, piece.tangent.y, piece.end.x, piece.end.y, bound.x, bound.y, bound.z}
      );
   }
   target.resize(grid_start, 0.0f);
   const auto grid = live ? outlinecurve::pieceGrid(pieces, text_grid_cells) : outlinecurve::PieceGrid{};
   pieceGrid(target, grid, live, roundUp(grid.entries.size(), text_entry_room), text_grid_cells);
   return live ? slotIndex(first) : std::to_string(first);
}

void SceneCodeBuilder::pieceGrid(
   std::vector<float>& target,
   const outlinecurve::PieceGrid& grid,
   bool live,
   std::size_t entry_capacity,
   int max_cells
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

std::string SceneCodeBuilder::ballList(const std::vector<SkeletonBall>& balls, int object_id)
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

}  // namespace scenecode
