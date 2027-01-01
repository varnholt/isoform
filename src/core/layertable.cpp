#include "core/layertable.h"

#include <algorithm>
#include <regex>

namespace
{
/// \brief where the shaders read number i of the layer whose row starts at `row`.
std::string numberAt(std::size_t i)
{
   return "layer_rows[row + " + std::to_string(1 + i / 4) + "]." + std::string(1, "xyzw"[i % 4]);
}

std::string rowCode(const std::vector<std::string>& four)
{
   return "vec4(" + four[0] + ", " + four[1] + ", " + four[2] + ", " + four[3] + ")";
}
}  // namespace

std::size_t LayerTable::add(const std::vector<Layer>& layers)
{
   std::vector<Row> rows;
   for (const auto& layer : layers)
   {
      Row row;
      row.layer = layer;
      row.mask = layer.mask.empty() ? -1 : kindOf(_masks, layer.mask, row.numbers);
      row.material = kindOf(_materials, layer.material, row.numbers);
      rows.push_back(row);
   }
   // looks with the same layers share them
   const auto same = std::ranges::search(_rows, rows).begin();
   const auto first = static_cast<std::size_t>(same - _rows.begin());
   if (same == _rows.end())
   {
      _rows.insert(_rows.end(), rows.begin(), rows.end());
   }
   return first;
}

bool LayerTable::empty() const
{
   return _rows.empty();
}

int LayerTable::kindOf(Kinds& kinds, const std::string& call, std::vector<std::string>& numbers)
{
   // a whole argument that is a float; whole numbers stay, as they may be choices the code needs to know
   static const std::regex number(R"(([(,] ?)(-?\d+(?:\.\d*(?:[eE][-+]?\d+)?|[eE][-+]?\d+))(?=[,)]))");
   std::string kind;
   auto rest = call.cbegin();
   for (std::sregex_iterator match(call.begin(), call.end(), number), end; match != end; ++match)
   {
      kind.append(rest, (*match)[0].first);
      kind += (*match)[1].str() + numberAt(numbers.size());
      numbers.push_back((*match)[2].str());
      rest = (*match)[0].second;
   }
   kind.append(rest, call.cend());
   return kinds.try_emplace(kind, static_cast<int>(kinds.size())).first->second;
}

std::string LayerTable::choice(const char* type, const char* name, const Kinds& kinds, const char* otherwise)
{
   std::string cases;
   for (const auto& [call, kind] : kinds)
   {
      cases += "      case " + std::to_string(kind) + ":\n         return " + call + ";\n";
   }
   return std::string(type) + " " + name + "(int kind, int row, SurfaceInfo info)\n{\n" +
          (cases.empty() ? std::string() : ("   switch (kind)\n   {\n" + cases + "   }\n")) + "   return " + otherwise + ";\n}\n\n";
}

std::string LayerTable::variables()
{
   return "// the layers that a look function wants over its look, see withLayers()\n"
          "int layers_first = 0;\n"
          "int layers_count = 0;\n"
          "SurfaceInfo layers_info;\n"
          "vec3 layers_relief = vec3(0.0);\n\n";
}

std::string LayerTable::code() const
{
   std::size_t most_numbers = 0;
   for (const auto& row : _rows)
   {
      most_numbers = std::max(most_numbers, row.numbers.size());
   }
   const auto stride = 1 + (most_numbers + 3) / 4;
   std::string entries;
   for (const auto& row : _rows)
   {
      const auto flags = (row.layer.inverted ? 1 : 0) + (row.layer.has_relief ? 2 : 0);
      entries +=
         (entries.empty() ? "" : ", ") +
         rowCode({std::to_string(row.mask) + ".0", std::to_string(row.material) + ".0", row.layer.amount, std::to_string(flags) + ".0"});
      auto numbers = row.numbers;
      numbers.resize(4 * (stride - 1), "0.0");
      for (std::size_t i = 0; i < numbers.size(); i += 4)
      {
         entries += ", " + rowCode({numbers[i], numbers[i + 1], numbers[i + 2], numbers[i + 3]});
      }
   }
   const auto size = std::to_string(stride * _rows.size());
   return "// A layer's first row: its mask (below 0: none), its material, how much of it shows, flags (1: the mask is turned\n"
          "// round, 2: it has the look's relief). The numbers of its mask and its material follow.\n"
          "const vec4 layer_rows[" +
          size + "] = vec4[" + size + "](" + entries + ");\n\n" + choice("float", "layerMask", _masks, "1.0") +
          choice("Look", "layerMaterial", _materials, "Look(vec3(0.0), 0.0, 0.0, vec3(0.0), 0.0)") +
          "// one loop for the layers of every look: written out one by one, they take Direct3D minutes to build\n"
          "Look withLayers(Look look)\n"
          "{\n"
          "   for (int i = SURFACE_LOOP_ZERO; i < layers_count; i++)\n"
          "   {\n"
          "      int row = " +
          std::to_string(stride) +
          " * (layers_first + i);\n"
          "      vec4 layer = layer_rows[row];\n"
          "      int flags = int(layer.w);\n"
          "      float mask = layerMask(int(layer.x), row, layers_info);\n"
          "      float cover = clamp(((flags & 1) != 0) ? (1.0 - mask) : mask, 0.0, 1.0) * layer.z;\n"
          "      look = mixLooks(look, layerMaterial(int(layer.y), row, layers_info), cover);\n"
          "      look_bump = mix(look_bump, ((flags & 2) != 0) ? layers_relief : vec3(0.0), cover);\n"
          "   }\n"
          "   return look;\n"
          "}\n\n";
}
