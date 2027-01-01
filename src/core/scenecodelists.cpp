#include "core/scenecodelists.h"

#include "core/scenecodebuilder.h"

#include "core/embeddedfiles.h"
#include "core/outlinecurve.h"
#include "core/skeleton.h"
#include "core/skeletonsurface.h"
#include "core/textoutline.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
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

constexpr float pair_steps = 32767.0f;
constexpr int text_count_bits = 12;  // of a loop's entry: how many pieces it has, below where they start

/// \brief two numbers from -1 to 1 in one word, 16 bits each; -1, 0 and 1 are exact.
std::uint32_t packedPair(const glm::vec2& pair)
{
   const auto steps = glm::uvec2(glm::round((glm::clamp(pair, -1.0f, 1.0f) + 1.0f) * pair_steps));
   return steps.x | (steps.y << 16);
}

glm::vec2 unpackedPair(std::uint32_t word)
{
   return glm::vec2(word & 0xffffu, word >> 16) / pair_steps - 1.0f;
}

/// \brief whether two stored pieces differ by rounding only, as in the same letter at two places of a text.
bool nearlySame(const glm::uvec2& a, const glm::uvec2& b)
{
   constexpr auto tolerance = 4.0f / pair_steps;
   const auto difference = glm::abs(glm::vec4(unpackedPair(a.x), unpackedPair(a.y)) - glm::vec4(unpackedPair(b.x), unpackedPair(b.y)));
   return glm::all(glm::lessThan(difference, glm::vec4(tolerance)));
}

/// \brief rewrites every source index] of code, where source ends in [, as a call function(index), brackets inside the
/// index included.
std::string readThrough(const std::string& code, std::string_view source, const std::string& function)
{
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

/// \brief a constant array of four numbers to an entry.
std::string rowsCode(const std::string& name, const std::vector<glm::vec4>& rows)
{
   std::vector<std::string> entries;
   for (const auto& row : rows)
   {
      entries.push_back(
         "vec4(" + floatLiteral(row.x) + ", " + floatLiteral(row.y) + ", " + floatLiteral(row.z) + ", " + floatLiteral(row.w) + ")"
      );
   }
   const auto size = std::to_string(rows.size());
   return "const vec4 " + name + "[" + size + "] = vec4[" + size + "](" + joined(entries) + ");\n\n";
}
}  // namespace

std::string SceneCodeBuilder::pointListCode() const
{
   if (!_uses_point_lists && !_uses_ball_lists && !usesCopies())
   {
      return {};
   }
   std::string code;
   std::string source = "P";
   // a long constant array is more than some drivers accept in one constructor (a text's many pieces): then the
   // values are split over several arrays and read through a function
   const auto chunked = (_binding == ParameterBinding::Baked) && (_baked_points.size() > baked_chunk_size) &&
                        (!_uses_ball_lists || usesShortBallLists()) && !_animated_point_lists;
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
         if (forShadertoy())
         {
            // four numbers to an entry: each entry takes the room of four either way, and drivers have little of it
            numbers.resize((numbers.size() + 3) / 4 * 4, "0.0");
            std::vector<std::string> entries;
            for (std::size_t i = 0; i < numbers.size(); i += 4)
            {
               entries.push_back("vec4(" + numbers[i] + ", " + numbers[i + 1] + ", " + numbers[i + 2] + ", " + numbers[i + 3] + ")");
            }
            const auto count = std::to_string(entries.size());
            code += "const vec4 " + name + "[" + count + "] = vec4[" + count + "](" + joined(entries) + ");\n";
            reader += "   if (i < " + std::to_string(end) + ")\n   {\n      int k = clamp(i - " + std::to_string(start) + ", 0, " +
                      std::to_string(end - start - 1) + ");\n      return " + name + "[k >> 2][k & 3];\n   }\n";
            continue;
         }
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
      if (numbers.empty())
      {
         numbers.push_back(floatLiteral(0.0f));  // only texts, which are stored apart: an array cannot be empty
      }
      const auto size = std::to_string(numbers.size());
      source = "point_lists";
      // a posed skeleton's links are written by animateScene(), so the list cannot be constant then
      code += std::string(_animated_point_lists ? "" : "const ") + "float point_lists[" + size + "] = float[" + size + "](" +
              joined(numbers) + ");\n\n";
   }
   if (_uses_point_lists && forShadertoy())
   {
      // a scene with texts only has no outlines, but an array cannot be empty
      code += rowsCode("outline_rows", _outline_rows.empty() ? std::vector<glm::vec4>(1, glm::vec4(0.0f)) : _outline_rows);
      code += embeddedText("shaders/pointlistpieces.glsl", _form);
   }
   else if (_uses_point_lists)
   {
      std::string lists = "int pointListCount(int list)\n{\n   return int(SOURCE[list] + 0.5);\n}\n\n";
      lists +=
         "vec3 pointListPoint(int list, int i)\n{\n   int k = list + 2 + 3 * i;\n   return vec3(SOURCE[k], SOURCE[k + 1], SOURCE[k + "
         "2]);\n}\n\n";
      // the outline's pieces, built from its points on the CPU (outlinecurve::pieces) with a bounding circle each
      lists += embeddedText("shaders/pointlistpieces.glsl", _form);
      code += chunked ? readThrough(lists, "SOURCE[", "pointListValue") : std::regex_replace(lists, std::regex("SOURCE"), source);
   }
   if (_uses_point_lists && (_binding == ParameterBinding::Live))
   {
      code += embeddedText("shaders/textdistance.glsl");
   }
   else if (!_baked_texts.empty())
   {
      code += bakedTextCode();
   }
   if (usesCopies())
   {
      const auto copies = embeddedText("shaders/copies.glsl");
      code += chunked ? readThrough(copies, "SOURCE[", "pointListValue") : std::regex_replace(copies, std::regex("SOURCE"), source);
   }
   if (!_ball_rows.empty())
   {
      code += rowsCode("ball_rows", _ball_rows);
   }
   if (_uses_ball_lists)
   {
      // a skeleton's links, built from its balls on the CPU (skeleton::links) with a bounding sphere each
      auto balls = embeddedText(usesShortBallLists() ? "shaders/balllist_short.glsl" : "shaders/balllist.glsl");
      if (_uses_coordinates)
      {
         balls += embeddedText("shaders/balllist_surface.glsl");
      }
      code += chunked ? readThrough(balls, "SOURCE[", "pointListValue") : std::regex_replace(balls, std::regex("SOURCE"), source);
   }
   return code;
}

std::string SceneCodeBuilder::bakedTextCode() const
{
   std::string code;
   std::string reader = "uvec2 textValue(int i)\n{\n   uvec4 pair = uvec4(0u);\n   int k = i >> 1;\n";
   const auto pairs = (_baked_texts.size() + 1) / 2;
   for (std::size_t start = 0; start < pairs; start += baked_chunk_size)
   {
      const auto end = std::min(start + baked_chunk_size, pairs);
      std::vector<std::string> values;
      for (auto i = start; i < end; ++i)
      {
         const auto first = _baked_texts[2 * i];
         const auto second = ((2 * i + 1) < _baked_texts.size()) ? _baked_texts[2 * i + 1] : glm::uvec2(0u);
         values.push_back(
            "uvec4(" + std::to_string(first.x) + "u, " + std::to_string(first.y) + "u, " + std::to_string(second.x) + "u, " +
            std::to_string(second.y) + "u)"
         );
      }
      const auto name = "texts_" + std::to_string(start / baked_chunk_size);
      const auto size = std::to_string(end - start);
      code += "const uvec4 " + name + "[" + size + "] = uvec4[" + size + "](" + joined(values) + ");\n";
      // clamped, as compilers check constant indices even in branches that are never taken
      reader += "   if ((k >= " + std::to_string(start) + ") && (k < " + std::to_string(end) + "))\n   {\n      pair = " + name +
                "[clamp(k - " + std::to_string(start) + ", 0, " + std::to_string(end - start - 1) + ")];\n   }\n";
   }
   return code + "\n" + reader + "   return ((i & 1) == 0) ? pair.xy : pair.zw;\n}\n\n" +
          readThrough(embeddedText("shaders/textdistance_baked.glsl", _form), "TEXTS[", "textValue");
}

std::string SceneCodeBuilder::bakedText(const std::vector<outlinecurve::Piece>& pieces)
{
   const auto loops = outlinecurve::loops(pieces);
   std::vector<glm::uvec2> head{{static_cast<std::uint32_t>(loops.size()), 0u}};
   for (const auto& loop : loops)
   {
      const glm::vec2 centre(loop.bound);
      const auto radius = std::max(loop.bound.z, 1e-6f) * (1.0f + 2.0f / pair_steps);  // the stored points may lie a step outside
      const auto stored = [&](const glm::vec2& point) { return unpackedPair(packedPair((point - centre) / radius)); };
      std::vector<glm::uvec2> values;
      for (auto i = loop.first; i < (loop.first + loop.count); ++i)
      {
         // rounding the ends turns the chord a little; the tangent turns with it, so lines stay straight and arcs keep
         // their bend
         const auto& piece = pieces[i];
         const auto chord = piece.end - piece.start;
         const auto stored_chord = stored(piece.end) - stored(piece.start);
         const glm::vec2 turn(glm::dot(chord, stored_chord), chord.x * stored_chord.y - chord.y * stored_chord.x);
         const auto length = glm::length(turn);
         auto tangent = piece.tangent;
         if (length > 0.0f)
         {
            tangent = glm::vec2(tangent.x * turn.x - tangent.y * turn.y, tangent.x * turn.y + tangent.y * turn.x) / length;
         }
         values.emplace_back(packedPair((piece.start - centre) / radius), packedPair(tangent));
      }
      head.emplace_back(std::bit_cast<std::uint32_t>(centre.x), std::bit_cast<std::uint32_t>(centre.y));
      head.emplace_back(
         std::bit_cast<std::uint32_t>(radius), (bakedLoop(values) << text_count_bits) | static_cast<std::uint32_t>(loop.count)
      );
   }
   const auto text = _baked_texts.size();
   _baked_texts.insert(_baked_texts.end(), head.begin(), head.end());
   return std::to_string(text);
}

std::uint32_t SceneCodeBuilder::bakedLoop(const std::vector<glm::uvec2>& values)
{
   const auto same = std::search(_baked_texts.begin(), _baked_texts.end(), values.begin(), values.end(), nearlySame);
   const auto first = static_cast<std::uint32_t>(same - _baked_texts.begin());
   if (same == _baked_texts.end())
   {
      _baked_texts.insert(_baked_texts.end(), values.begin(), values.end());
   }
   return first;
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

std::vector<outlinecurve::Piece> textPieces(const NodeType& type, const NodeInstance& instance)
{
   // the shader only reads the finished pieces, so what shapes the layout is applied here
   const auto valueOf = [&](const char* name)
   {
      const auto index = type.parameterIndex(name);
      return ((index >= 0) && (static_cast<std::size_t>(index) < instance.values.size())) ? instance.values[index].x : 0.0f;
   };
   const auto choice = [&](const char* name) { return std::clamp(static_cast<int>(std::lround(valueOf(name))), 0, 2); };
   if (type.parameterIndex("ring_radius") < 0)
   {
      return textoutline::pieces(instance.text, valueOf("spacing"), static_cast<textoutline::Alignment>(choice("align")));
   }
   textoutline::Circle circle;
   circle.radius = valueOf("ring_radius") / std::max(valueOf("size"), 1e-3f);
   circle.start_degrees = valueOf("start_angle");
   circle.sweep_degrees = valueOf("sweep_angle");
   circle.facing = static_cast<textoutline::Facing>(choice("facing"));
   return textoutline::piecesRound(instance.text, valueOf("spacing"), circle);
}

std::size_t packTextList(std::vector<float>& target, const std::vector<outlinecurve::Piece>& pieces)
{
   constexpr std::size_t values_per_piece = 9;
   const auto first = target.size();
   const auto pieces_start = first + 2;
   target.push_back(0.0f);  // no points
   target.push_back(static_cast<float>(pieces_start));
   const auto roundUp = [](std::size_t value, std::size_t step) { return ((value + step) / step) * step; };
   const auto piece_capacity = roundUp(pieces.size(), text_piece_room);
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
   const auto grid = outlinecurve::pieceGrid(pieces, text_grid_cells);
   pieceGrid(target, grid, true, roundUp(grid.entries.size(), text_entry_room), text_grid_cells);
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
   if (forShadertoy())
   {
      return shortPointList(outlinecurve::flatten(points));
   }
   const auto live = (_binding == ParameterBinding::Live);
   const auto first = packPointList(live ? _parameters : _baked_points, points, live);
   return live ? slotIndex(first) : std::to_string(first);
}

std::string SceneCodeBuilder::shortPointList(const std::vector<glm::vec3>& points)
{
   constexpr auto least_length = 1e-6f;  // a shorter piece is a point that its neighbours hold
   std::vector<glm::vec4> rows(1);
   for (const auto& piece : outlinecurve::pieces(points))
   {
      const auto chord = piece.end - piece.start;
      const auto length_squared = glm::dot(chord, chord);
      if (length_squared < least_length * least_length)
      {
         continue;
      }
      const auto bend = 2.0f * (piece.tangent.x * chord.y - piece.tangent.y * chord.x) / length_squared;
      rows.emplace_back(piece.start, piece.tangent);
      rows.emplace_back(piece.end, bend, 0.0f);
   }
   rows.front() = glm::vec4(static_cast<float>(points.size()), static_cast<float>(rows.size() / 2), 0.0f, 0.0f);
   // an outline that several objects use is stored once
   const auto same = std::ranges::search(_outline_rows, rows).begin();
   const auto first = same - _outline_rows.begin();
   if (same == _outline_rows.end())
   {
      _outline_rows.insert(_outline_rows.end(), rows.begin(), rows.end());
   }
   return std::to_string(first);
}

std::string SceneCodeBuilder::textList(const std::vector<outlinecurve::Piece>& pieces)
{
   _uses_point_lists = true;
   return (_binding == ParameterBinding::Live) ? slotIndex(packTextList(_parameters, pieces)) : bakedText(pieces);
}

std::string SceneCodeBuilder::groundList(const HeightGrid& ground)
{
   const auto live = (_binding == ParameterBinding::Live);
   auto& target = live ? _parameters : _baked_points;
   const auto first = target.size();
   const auto values = ground.shaderValues();
   target.insert(target.end(), values.begin(), values.end());
   return live ? slotIndex(first) : std::to_string(first);
}

bool SceneCodeBuilder::usesShortBallLists() const
{
   return forShadertoy() && (_animation == nullptr);
}

std::string SceneCodeBuilder::shortBallList(const std::vector<SkeletonBall>& balls)
{
   const auto posed = skeleton::posed(balls);
   const auto links = skeleton::links(posed);
   const auto rows = skeleton::shortLinks(posed);
   const auto first = _ball_rows.size();
   _ball_rows.emplace_back(static_cast<float>(links.size()), 0.0f, 0.0f, 0.0f);
   for (std::size_t i = 0; i < rows.size(); ++i)
   {
      const auto& row = rows[i];
      const auto reach = (i < links.size()) ? links[i].bound.w : 0.0f;
      _ball_rows.emplace_back(row.position, row.radius);
      _ball_rows.emplace_back(row.from, row.first_child, row.child_count, reach);
   }
   return std::to_string(first);
}

std::string SceneCodeBuilder::ballList(const std::vector<SkeletonBall>& balls, int object_id, BallListLayout layout)
{
   _uses_ball_lists = true;
   if ((layout == BallListLayout::Links) && usesShortBallLists())
   {
      return shortBallList(balls);
   }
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
