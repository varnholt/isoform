#include "core/scenecodelists.h"

#include "core/scenecodebuilder.h"

#include "core/embeddedfiles.h"
#include "core/outlinecurve.h"
#include "core/skeleton.h"
#include "core/skeletonsurface.h"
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
      // the outline's pieces, built from its points on the CPU (outlinecurve::pieces) with a bounding circle each
      lists += embeddedText("shaders/pointlistpieces.glsl");
      code += chunked ? readThrough(lists, "pointListValue") : std::regex_replace(lists, std::regex("SOURCE"), source);
   }
   if (_uses_ball_lists)
   {
      // a skeleton's links, built from its balls on the CPU (skeleton::links) with a bounding sphere each
      auto balls = embeddedText("shaders/balllist.glsl");
      if (_uses_coordinates)
      {
         balls += embeddedText("shaders/balllist_surface.glsl");
      }
      code += std::regex_replace(balls, std::regex("SOURCE"), source);
   }
   return code;
}

std::size_t packPointList(std::vector<float>& target, const std::vector<glm::vec3>& points, bool live)
{
   constexpr int pieces_per_point = 3;  // the biarc into each point and the arc of its rounded corner
   constexpr std::size_t values_per_piece = 9;
   const auto flat = outlinecurve::flatten(points);
   const auto count = static_cast<int>(flat.size());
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
   return first;
}

std::size_t packTextList(std::vector<float>& target, const std::string& text, float spacing, int alignment, bool live)
{
   constexpr std::size_t values_per_piece = 9;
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
   return first;
}

std::size_t ballListStride(BallListLayout layout)
{
   return values_per_link + ((layout == BallListLayout::WithSurfaces) ? static_cast<std::size_t>(skeleton::values_per_surface_link) : 0);
}

void pieceGrid(std::vector<float>& target, const outlinecurve::PieceGrid& grid, bool live, std::size_t entry_capacity, int max_cells)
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

std::size_t packBallList(std::vector<float>& target, const std::vector<SkeletonBall>& balls, BallListLayout layout, bool live)
{
   const auto first = target.size();
   const auto posed = skeleton::posed(balls);
   const auto links = skeleton::links(posed);
   const auto with_surfaces = (layout == BallListLayout::WithSurfaces);
   const auto surfaces = with_surfaces ? skeleton::surfaceLinks(posed) : std::vector<skeleton::SurfaceLink>{};
   const auto stride = ballListStride(layout);
   target.push_back(static_cast<float>(links.size()));
   for (std::size_t i = 0; i < links.size(); ++i)
   {
      const auto& link = links[i];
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
      if (with_surfaces)
      {
         const auto& surface = surfaces[i];
         target.insert(
            target.end(),
            {static_cast<float>(surface.part),
             surface.along_at_near,
             surface.part_length,
             surface.near_is_second ? 1.0f : 0.0f,
             surface.axis.x,
             surface.axis.y,
             surface.axis.z,
             surface.seam.x,
             surface.seam.y,
             surface.seam.z,
             surface.mirrored ? 1.0f : 0.0f,
             static_cast<float>(surface.previous),
             static_cast<float>(surface.next),
             surface.far_belongs_to_another ? 1.0f : 0.0f,
             static_cast<float>(surface.host)}
         );
      }
   }
   if (live)
   {
      target.resize(first + 1 + stride * static_cast<std::size_t>(max_skeleton_balls), 0.0f);
   }
   return first;
}

std::string SceneCodeBuilder::pointList(const std::vector<glm::vec3>& points)
{
   _uses_point_lists = true;
   const auto live = (_binding == ParameterBinding::Live);
   const auto first = packPointList(live ? _parameters : _baked_points, points, live);
   return live ? slotIndex(first) : std::to_string(first);
}

std::string SceneCodeBuilder::textList(const std::string& text, float spacing, int alignment)
{
   _uses_point_lists = true;
   const auto live = (_binding == ParameterBinding::Live);
   const auto first = packTextList(live ? _parameters : _baked_points, text, spacing, alignment, live);
   return live ? slotIndex(first) : std::to_string(first);
}

std::string SceneCodeBuilder::ballList(const std::vector<SkeletonBall>& balls, int object_id, BallListLayout layout)
{
   _uses_ball_lists = true;
   const auto live = (_binding == ParameterBinding::Live);
   auto& target = live ? _parameters : _baked_points;
   if (!live)
   {
      animatePose(balls, object_id, target.size(), ballListStride(layout));
   }
   const auto first = packBallList(target, balls, layout, live);
   return live ? slotIndex(first) : std::to_string(first);
}

}  // namespace scenecode
