#include "core/scenecodebuilder.h"

#include "core/embeddedfiles.h"
#include "core/surfacemap.h"

#include <glm/mat4x4.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace scenecode
{

namespace
{
constexpr auto default_look = "Look(vec3(0.75, 0.75, 0.78), 0.45, 0.0, vec3(0.0), 0.0)";  // a shape without material layers
// Layers above the base are only worked out near the shape's own surface; farther away the shape cannot show
// at the hit point (blends reach a few mm at most), and masks that measure the shape are costly.
constexpr auto layer_reach_mm = "8.0";
// how far apart a bump pattern is read to find its slope: finer than the finest pattern detail, the fibres of yarn and hair
constexpr auto bump_step_mm = "0.03";

/// \brief true for the name of a parameter that is 0 and that the material's code never changes.
bool isFixedZero(const NodeType& material, const std::vector<glm::vec3>& values, const std::string& name)
{
   for (std::size_t i = 0; i < std::min(values.size(), material.parameters.size()); ++i)
   {
      if (material.parameters[i].name == name)
      {
         return (values[i].x == 0.0f) && !std::regex_search(material.code, std::regex("\\b" + name + R"(\s*[-+*/]?=[^=])"));
      }
   }
   return false;
}

/// \brief the arguments of a call without spaces, from position on up to its closing bracket or the end.
std::vector<std::string> splitArguments(const std::string& text, std::size_t position)
{
   std::vector<std::string> arguments(1);
   auto depth = 0;
   for (; position < text.size(); ++position)
   {
      const auto c = text[position];
      if ((c == ')') && (depth == 0))
      {
         break;
      }
      depth += ((c == '(') ? 1 : 0) - ((c == ')') ? 1 : 0);
      if ((c == ',') && (depth == 0))
      {
         arguments.emplace_back();
      }
      else if (!std::isspace(static_cast<unsigned char>(c)))
      {
         arguments.back() += c;
      }
   }
   return arguments;
}

/// \brief true unless every Look the material builds has no transmission: shadow rays then need not compute it.
/// Code it cannot read through (a Look built field by field, or none built at all) counts as see-through.
/// \param fixed_values the material's parameters where they are written into the code: one of 0 lets no light through
bool canBeSeeThrough(const NodeType& material, const std::vector<glm::vec3>* fixed_values)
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
      const auto arguments = splitArguments(code, static_cast<std::size_t>(it->position(0) + it->length(0)));
      if ((arguments.size() >= 5) && (arguments[4] != "0.0") && (arguments[4] != "0") &&
          ((fixed_values == nullptr) || !isFixedZero(material, *fixed_values, arguments[4])))
      {
         return true;
      }
   }
   return !built;
}

/// \brief a call that measures the shape around a point; how it asks for the look's own point is in the third group.
const std::regex shape_measure(
   R"(\b(shapeAround|surfaceCurvature|surfaceOcclusion)\s*\((\s*info\.position\s*,\s*info\.normal\s*,\s*(\w+))?)"
);
}  // namespace

void SceneCodeBuilder::noteShapeSizes(const NodeType& mask, const std::string& arguments)
{
   const auto values = splitArguments(arguments, arguments.find(',') + 1);
   for (std::sregex_iterator it(mask.code.cbegin(), mask.code.cend(), shape_measure), end; it != end; ++it)
   {
      const auto parameter = std::ranges::find(mask.parameters, it->str(3), &ParameterSpec::name);
      const auto position = static_cast<std::size_t>(parameter - mask.parameters.begin());
      const auto is_number = (position < values.size()) && std::regex_match(values[position], std::regex(R"([0-9.]+(e[-+]?[0-9]+)?)"));
      if ((parameter == mask.parameters.end()) || !is_number)
      {
         _shape_sizes_known = false;
         return;
      }
      const auto size = std::ranges::find(_shape_sizes, values[position]);
      _noted_sizes.insert(static_cast<std::size_t>(size - _shape_sizes.begin()));
      if (size == _shape_sizes.end())
      {
         _shape_sizes.push_back(values[position]);
      }
   }
}

std::vector<std::string> SceneCodeBuilder::shapeSizes() const
{
   const auto measures_elsewhere = [](const auto& used)
   { return (used.second->kind != NodeKind::Mask) && std::regex_search(used.second->code, shape_measure); };
   const auto known = forShadertoy() && _shape_sizes_known && std::ranges::none_of(_used_types, measures_elsewhere);
   return known ? _shape_sizes : std::vector<std::string>();
}

std::string SceneCodeBuilder::surfaceCode(
   const std::string& root_call,
   const std::string& remember_point,
   const std::map<std::string, int>& kinds
) const
{
   const auto dispatch = [&](const char* type, const char* name, const char* prefix, const std::string& fallback, Template which)
   {
      const auto lays_layers = (which == Template::Look) && !_layers.empty();
      std::string cases;
      for (const auto& [look, code] : _definitions[which])
      {
         const auto call = prefix + look + "(q, shape_d, b);\n";
         cases += "      case " + std::to_string(kinds.at(look)) + ":\n" +
                  (lays_layers ? ("         found = " + call + "         break;\n") : ("         return " + call));
      }
      if (lays_layers)
      {
         return std::string(type) + " " + name +
                "(int look, int b, vec3 q, float shape_d)\n{\n   layers_count = 0;\n   Look found = " + fallback + ";\n" +
                switchCode("look", cases) + "   return withLayers(found);\n}\n\n";
      }
      return std::string(type) + " " + name + "(int look, int b, vec3 q, float shape_d)\n{\n" + switchCode("look", cases) + "   return " +
             fallback + ";\n}\n\n";
   };
   std::string code = _layers.empty() ? std::string() : _layers.code();
   code += dispatch("Look", "lookOf", "", default_look, Template::Look);
   if (!shapeSizes().empty())
   {
      std::string cases;
      for (const auto& [look, sizes] : _look_sizes)
      {
         std::string asks;
         for (const auto size : sizes)
         {
            asks += (asks.empty() ? "(size == " : " || (size == ") + std::to_string(size) + ")";
         }
         cases += "         case " + std::to_string(kinds.at(look)) + ":\n            asks = asks || " + asks + ";\n            break;\n";
      }
      code +=
         "// whether a look of the surfaces recorded last asks about SHAPE_SIZES[size]\n"
         "bool looksAskSize(int size)\n{\n   bool asks = false;\n" +
         std::string(
            _one_record ? "   {\n      switch (surface_record.look)\n      {\n"
                        : "   for (int i = 0; i < surface_slot_count; i++)\n   {\n      switch (surface_slot_look[i])\n      {\n"
         ) +
         cases + "      }\n   }\n   return asks;\n}\n\n";
   }
   code += dispatch("float", "transmissionOf", "transmission_", "0.0", Template::Transmission);
   if (_one_record)
   {
      return code + oneRecordSurfaceCode();
   }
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
   code += std::string(
              "Surface trackedSurface(float d)\n"
              "{\n"
              "   Surface s = Surface(d, vec3(0.0), 0.0, 0.0, vec3(0.0), 0.0, surface_id);\n"
              "   float total = 0.0;\n"
           ) +
           (_uses_bump ? "   surface_bump = vec3(0.0);\n" : "") +
           "   for (int i = 0; i < surface_slot_count; i++)\n"
           "   {\n"
           "      surface_part = surface_slot_part[i];\n"
           "      float w = surface_slot_weight[i];\n" +
           std::string(_uses_bump ? "      look_bump = vec3(0.0);\n" : "") +
           "      Look look = lookOf(surface_slot_look[i], surface_slot_look_base[i], surface_slot_point[i], surface_slot_shape[i]);\n" +
           std::string(_uses_bump ? "      surface_bump += w * look_bump;\n" : "") +
           std::string(usesCopies() ? "      look.color = tintedColor(look.color, surface_slot_tint[i]);\n" : "") +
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
           "   }\n" +
           std::string(_uses_bump ? "   surface_bump /= total;\n" : "") +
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
   code += forShadertoy() ? std::string("float trackedTransmission()\n{\n")
                          : std::string("float mapTransmission(vec3 p)\n{\n   trackSurfaces(p);\n");
   code +=
      "   float transmission = 0.0;\n"
      "   float total = 0.0;\n"
      "   for (int i = 0; i < surface_slot_count; i++)\n"
      "   {\n"
      "      surface_part = surface_slot_part[i];\n"
      "      float w = surface_slot_weight[i];\n"
      "      transmission += w * transmissionOf(surface_slot_look[i], surface_slot_look_base[i], surface_slot_point[i], "
      "surface_slot_shape[i]);\n"
      "      total += w;\n"
      "   }\n"
      "   return (total > 0.0) ? transmission / total : 0.0;\n"
      "}\n";
   return code;
}

std::string SceneCodeBuilder::oneRecordSurfaceCode() const
{
   const std::string look_arguments = "(surface_record.look, surface_record.look_base, surface_record.point, surface_record.shape)";
   return "Surface trackedSurface(float d)\n"
          "{\n"
          "   surface_part = surface_record.part;\n" +
          std::string(_uses_bump ? "   look_bump = vec3(0.0);\n" : "") + "   Look look = lookOf" + look_arguments + ";\n" +
          std::string(_uses_bump ? "   surface_bump = look_bump;\n" : "") +
          "   return Surface(d, look.color, look.roughness, look.metallic, look.emission, look.transmission, surface_id);\n"
          "}\n\n"
          "float trackedTransmission()\n"
          "{\n"
          "   surface_part = surface_record.part;\n"
          "   return transmissionOf" +
          look_arguments +
          ";\n"
          "}\n";
}

std::pair<std::string, std::size_t> SceneCodeBuilder::emitLook(
   const SceneObject& object,
   const glm::mat4& world_to_object,
   const std::string& world_to_object_code,
   bool is_volume
)
{
   const auto first = _parameters.size();
   if (_binding == ParameterBinding::Live)
   {
      _template_base = first;
   }
   const auto body = _surface_check ? surfaceCheckStatements(object, world_to_object, world_to_object_code)
                                    : (lookStatements(object, "q", world_to_object, world_to_object_code) +
                                       (is_volume ? surfaceColorStatements(object, "q") : std::string()));
   _template_base.reset();
   const auto name = templateName("look_", body);
   if (!_noted_sizes.empty())
   {
      _look_sizes[name].merge(_noted_sizes);
      _noted_sizes.clear();
   }
   _definitions[Template::Look].try_emplace(name, "Look " + name + "(vec3 q, float shape_d, int b)\n{\n" + body + "   return look;\n}\n\n");
   // shadow rays ask see-through looks for their transmission alone; opaque ones are left out of that
   const auto fixed = forShadertoy() && (_animation == nullptr);
   const auto see_through =
      !_surface_check && std::any_of(
                            object.material.begin(),
                            object.material.end(),
                            [&](const MaterialLayer& layer)
                            {
                               const auto* type = layer.look.enabled ? _library.find(layer.look.type_id) : nullptr;
                               return (type != nullptr) && canBeSeeThrough(*type, fixed ? &layer.look.values : nullptr);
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

std::string SceneCodeBuilder::volumeSampler(const SceneObject& object)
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
      // a sculpted object's distance: its grid read with the hardware's trilinear filter; outside the grid, the border
      // value plus the distance to the grid's box. Trilinear reads leave the gradient jumping at every cell, which shades
      // a sculpt like sand. Near the surface the distance comes from a cubic B-spline instead, built from eight linear
      // reads (Sigg and Hadwiger, GPU Gems 2, chapter 20); it blends back to trilinear between 1.5 and 2.5 cells away.
      _volume_declarations += embeddedText("shaders/sampledvolume.glsl");
   }
   const auto name = "volume_" + std::to_string(object.id);
   _volume_declarations += "layout(binding = " + std::to_string(first_volume_texture_unit + static_cast<int>(_volume_ids.size())) +
                           ") uniform sampler3D " + name + ";\n\n";
   _volume_ids.push_back(object.id);
   _volumes.push_back(object.volume);
   return name;
}

std::string SceneCodeBuilder::surfaceColorStatements(const SceneObject& object, const std::string& point)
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

std::string SceneCodeBuilder::surfaceCoordinatesCode(const SceneObject& object)
{
   if (object.kind != SceneObject::Kind::Shape)
   {
      return no_surface_coordinates;
   }
   std::string code = no_surface_coordinates;
   const NodeType* type = _library.find(object.shape.type_id);
   if ((type != nullptr) && (type->kind == NodeKind::Primitive) && type->has_coordinates)
   {
      code = entryFunctionName(*type, "coordinates") + "(@P@" +
             makeCall(*type, object.shape, object.id, "shape", BallListLayout::WithSurfaces).arguments + ")";
   }
   else if ((type != nullptr) && (type->kind == NodeKind::Profile))
   {
      code = liftCoordinatesCode(object, *type);
   }
   // Surface Map modifiers change them in stack order, whatever their place among the modifiers that change the shape
   for (std::size_t i = 0; i < object.modifiers.size(); ++i)
   {
      const NodeInstance& modifier = object.modifiers[i];
      const NodeType* modifier_type = modifier.enabled ? _library.find(modifier.type_id) : nullptr;
      if ((modifier_type != nullptr) && (modifier_type->kind == NodeKind::Modifier) && modifier_type->has_coordinates &&
          !modifier_type->has_lift)
      {
         code = entryFunctionName(*modifier_type, "coordinates") + "(@P@, " + code +
                makeCall(*modifier_type, modifier, object.id, "modifier." + std::to_string(i)).arguments + ")";
         code = partFixesCode(code, modifier.part_fixes);
      }
   }
   return code;
}

std::string SceneCodeBuilder::partFixesCode(std::string coordinates, const std::vector<SurfacePartFix>& fixes)
{
   // every fix is written, neutral ones too, so dragging one only changes values and keeps the code
   for (const auto& fix : fixes)
   {
      _uses_part_fixes = true;
      const auto part = number(static_cast<float>(fix.part));
      const auto from_other_end = number(fix.from_other_end ? 1.0f : 0.0f);
      const auto reversed = number(fix.reversed ? 1.0f : 0.0f);
      const auto seam_turn = number(glm::radians(fix.seam_turn_degrees));
      coordinates = "surfaceFixPart(" + coordinates + ", " + part + ", " + from_other_end + ", " + reversed + ", " + seam_turn + ")";
   }
   return coordinates;
}

std::string SceneCodeBuilder::surfaceCheckStatements(
   const SceneObject& object,
   const glm::mat4& world_to_object,
   const std::string& world_to_object_code
)
{
   return shapeNormalStatement(object, world_to_object, world_to_object_code) +
          "   SurfaceCoordinates coordinates = " + withPoint(surfaceCoordinatesCode(object), "q") +
          ";\n"
          "   Look look = Look(vec3(coordinates.around, coordinates.along, coordinates.part + 1.0), coordinates.ring, "
          "coordinates.part_length, "
          "vec3(coordinates.ring, coordinates.part_length, 0.0), 0.0);\n";
}

std::string SceneCodeBuilder::coordinatesArgument(const std::string& coordinates) const
{
   // SurfaceInfo has the coordinates only in scenes that read them (see surfaceCode)
   return _uses_coordinates ? (", " + coordinates) : std::string();
}

std::string SceneCodeBuilder::coordinatesAround(const LayerSurface& surface)
{
   return "   // at the corners where reliefs are read, and last at the point itself: one loop, so the shader holds their code once\n"
          "   SurfaceCoordinates coordinates_around[5];\n"
          "   for (int k = SURFACE_LOOP_ZERO; k < 5; k++)\n   {\n"
          "      vec3 corner = (k < 4) ? 2.0 * vec3(((k + 3) >> 1) & 1, (k >> 1) & 1, k & 1) - 1.0 : vec3(0.0);\n"
          "      coordinates_around[k] = " +
          withPoint(surface.coordinates, surface.shape_point + " + corner * " + bump_step_mm) +
          ";\n   }\n   SurfaceCoordinates coordinates = coordinates_around[4];\n";
}

std::optional<SceneCodeBuilder::BumpCode> SceneCodeBuilder::bumpStatements(
   const SceneObject& object,
   const MaterialLayer& layer,
   std::size_t index,
   const LayerSurface& surface,
   const glm::mat4& world_to_object
)
{
   if (layer.bump.empty())
   {
      return std::nullopt;
   }
   const NodeType* pattern_type = resolve(object, layer.bump.pattern, NodeKind::Pattern);
   if (pattern_type == nullptr)
   {
      return std::nullopt;
   }
   _uses_bump = true;
   const auto target = "material." + std::to_string(index) + ".bump";
   const auto arguments = makeCall(*pattern_type, layer.bump.pattern, object.id, target).arguments;
   const auto scalar = [&](float v) { return parameterValue(amount_spec, glm::vec3(v)); };
   const auto name = "bump_" + std::to_string(index);
   const auto& layer_info = surface.info;
   // a pattern that follows how the shape is built reads the coordinates at each corner too, so its slope follows them
   auto coordinates = layer_info + ".coordinates";
   auto corner_point = layer_info + ".local + corner * " + bump_step_mm;
   std::string corner_coordinates;
   auto reads_corners = false;
   const auto along_surface = layer.space == MaterialSpace::AlongSurface;
   if ((pattern_type->reads_coordinates || along_surface) && (surface.coordinates != no_surface_coordinates))
   {
      reads_corners = true;
      const auto at = forShadertoy() ? std::string("coordinates_around[k]")
                                     : withPoint(surface.coordinates, surface.shape_point + " + corner * " + bump_step_mm);
      corner_coordinates = "      SurfaceCoordinates at = " + at + ";\n";
      coordinates = "at";
      if (along_surface)
      {
         corner_point = "surfaceLayout(at, " + corner_point + ")";
      }
   }
   BumpCode code;
   code.reads_corners = reads_corners;
   code.height = name + "_height";
   code.slope = name + "_slope";
   code.shade = scalar(layer.bump.shade);
   // The pattern is read at the four corners of a small tetrahedron around the point: their average is the height, and
   // their differences the slope (as sceneNormal() finds the normal). The slope is found in the layer's space and taken
   // to the world with the object's turn and scale; Follow modifiers ignores the bends of the modifiers here.
   code.statements = "   float " + code.height + " = 0.0;\n   vec3 " + code.slope +
                     " = vec3(0.0);\n   for (int k = SURFACE_LOOP_ZERO; k < 4; k++)\n   {\n" +
                     "      vec3 corner = 2.0 * vec3(((k + 3) >> 1) & 1, (k >> 1) & 1, k & 1) - 1.0;\n" + corner_coordinates +
                     "      float h = clamp(" + entryFunctionName(*pattern_type, "pattern") + "(SurfaceInfo(" + layer_info + ".position, " +
                     corner_point + ", " + layer_info + ".normal" + coordinatesArgument(coordinates) + ")" + arguments + "), 0.0, 1.0);\n" +
                     "      " + code.height + " += 0.25 * h;\n      " + code.slope + " += corner * h;\n   }\n";
   std::string to_world;
   if (layer.space != MaterialSpace::World)
   {
      to_world = "transpose(" + objectTurnCode(world_to_object) + ") * ";
   }
   code.statements +=
      "   " + code.slope + " = " + to_world + code.slope + " * (" + scalar(layer.bump.strength) + " / (4.0 * " + bump_step_mm + "));\n";
   return code;
}

std::string SceneCodeBuilder::objectTurnCode(const glm::mat4& world_to_object)
{
   if (_binding == ParameterBinding::Live)
   {
      return "mat3(" + liveMatrix(world_to_object) + ")";
   }
   std::string turn = "mat3(";
   for (auto column = 0; column < 3; ++column)
   {
      for (auto row = 0; row < 3; ++row)
      {
         turn += number(world_to_object[column][row]) + (((column == 2) && (row == 2)) ? ")" : ", ");
      }
   }
   return turn;
}

std::string
SceneCodeBuilder::shapeNormalStatement(const SceneObject& object, const glm::mat4& world_to_object, const std::string& world_to_object_code)
{
   if (!readsShapeNormal(object))
   {
      return {};
   }
   // Box (by surface) picks its side by the surface's direction in the shape's space; the bends of modifiers are left out
   const auto turn = world_to_object_code.empty() ? objectTurnCode(world_to_object) : ("mat3(" + world_to_object_code + ")");
   return "   surface_shape_normal = transpose(inverse(" + turn + ")) * surface_normal;\n";
}

bool SceneCodeBuilder::readsShapeNormal(const SceneObject& object) const
{
   for (const auto& modifier : object.modifiers)
   {
      const NodeType* type = modifier.enabled ? _library.find(modifier.type_id) : nullptr;
      if ((type != nullptr) && surfacemap::isSurfaceMap(*type) && (surfacemap::modeOf(*type, modifier) == surfacemap::Mode::BoxBySurface))
      {
         return true;
      }
   }
   return false;
}

std::string SceneCodeBuilder::lookStatements(
   const SceneObject& object,
   const std::string& warped_point,
   const glm::mat4& world_to_object,
   const std::string& world_to_object_code
)
{
   std::string infos;
   std::map<std::string, BumpCode> reliefs;  // by their statements, see below
   // the coordinates are worked out once, at the point the shape itself is measured at, whichever space a layer uses
   LayerSurface surface{.coordinates = no_surface_coordinates, .shape_point = warped_point};
   std::string coordinates_here = no_surface_coordinates;
   std::size_t coordinates_position = 0;  // where infos gets their statement, once it is known who reads them
   auto reads_corners = false;
   if (readsSurfaceCoordinates(object))
   {
      surface.coordinates = surfaceCoordinatesCode(object);
      if (surface.coordinates != no_surface_coordinates)
      {
         infos += shapeNormalStatement(object, world_to_object, world_to_object_code);
         coordinates_position = infos.size();
         coordinates_here = "coordinates";
      }
   }
   std::set<MaterialSpace> declared;
   const auto info = [&](MaterialSpace space) -> std::string
   {
      // follow-modifiers keeps the plain name, so the code of scenes from before the setting stays as it was
      const std::string name = (space == MaterialSpace::FollowModifiers) ? "info" : (std::string(materialSpaceName(space)) + "_info");
      if (declared.insert(space).second)
      {
         std::string point = warped_point;
         const auto as_placed = (space == MaterialSpace::Object) || (space == MaterialSpace::AlongSurface);
         if (as_placed && _below_copies)
         {
            // every copy is somewhere else, so the pattern goes by the original
         }
         else if (as_placed && !world_to_object_code.empty())
         {
            point = "(" + world_to_object_code + " * vec4(surface_world, 1.0)).xyz";
         }
         else if (as_placed)
         {
            point = transformedPoint(world_to_object, "surface_world");
         }
         else if (space == MaterialSpace::World)
         {
            point = "surface_world";
         }
         if ((space == MaterialSpace::AlongSurface) && (coordinates_here != no_surface_coordinates))
         {
            point = "surfaceLayout(" + coordinates_here + ", " + point + ")";
         }
         infos += "   SurfaceInfo " + name + " = SurfaceInfo(surface_world, " + point + ", surface_normal" +
                  coordinatesArgument(coordinates_here) + ");\n";
      }
      return name;
   };

   std::string base = default_look;
   std::string base_bump = "vec3(0.0)";
   auto has_bump = false;
   struct UpperLayer
   {
      std::string look_call;
      std::string coverage;
      std::string bump;
      LayerTable::Layer row;
   };
   std::vector<UpperLayer> layers;
   // whether every layer can be a row of the Shadertoy's layer table. Looks that light shines through stay whole, as
   // transmissionOf() needs them, and so do those that set something aside for a layer's mask or picture.
   auto fits_table = forShadertoy() && (_animation == nullptr) && !_surface_check;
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
      fits_table = fits_table && !canBeSeeThrough(*look_type, &layer.look.values) && !layer.image.bytes;
      const auto layer_target = "material." + std::to_string(i);  // the layer's animation targets start with this
      auto look_call = entryFunctionName(*look_type, "material") + "(" + layer_info +
                       makeCall(*look_type, layer.look, object.id, layer_target).arguments + ")";
      const auto plain_look = look_call;
      std::string alpha;
      const auto& im = layer.image;
      if (im.bytes)
      {
         const auto slot =
            std::find_if(_images.begin(), _images.end(), [&](const auto& bytes) { return bytes == im.bytes || *bytes == *im.bytes; }) -
            _images.begin();
         if (slot >= 14)
         {
            addError(object, "Image omitted: limit of 14 distinct images reached");
            // the layer looks as if its picture were blank, so a lit display stays dark instead of glowing white
            look_call = "imageLook(" + look_call + ", vec3(0.0), 0.0)";
            _images_left_out = true;
            alpha = "0.0";  // a decal over other layers must not cover them
         }
         else
         {
            if (slot == static_cast<std::ptrdiff_t>(_images.size()))
            {
               _images.push_back(im.bytes);
               _image_names.push_back(im.name);
            }
            const auto scalar = [&](float v) { return parameterValue(amount_spec, glm::vec3(v)); };
            std::string normal = "surface_normal";
            if (layer.space != MaterialSpace::World)
            {
               const auto turn = world_to_object_code.empty() ? objectTurnCode(world_to_object) : ("mat3(" + world_to_object_code + ")");
               normal = "transpose(inverse(" + turn + ")) * surface_normal";
            }
            const auto name = "texel_" + std::to_string(i);
            const auto picture = (_binding == ParameterBinding::Baked) ? std::to_string(slot) : ("layer_image_" + std::to_string(slot));
            const auto placement = scalar(im.width) + ", " + scalar(im.angle) + ", vec2(" + scalar(im.x) + ", " + scalar(im.y) + "), " +
                                   (im.repeat ? "true" : "false") + ");\n";
            if (im.projection == image_projection_surface)
            {
               // a decal: no coordinates (a shape that gives none, and no Surface Map) leaves it out
               const auto coordinates =
                  (coordinates_here == no_surface_coordinates) ? no_surface_coordinates : (layer_info + ".coordinates");
               infos +=
                  "   vec4 " + name + " = decalImage(" + picture + ", " + coordinates + ", " + std::to_string(im.part) + ".0, " + placement;
               _uses_decals = true;
            }
            else
            {
               infos += "   vec4 " + name + " = mappedImage(" + picture + ", " + layer_info + ".local, " + normal + ", " +
                        std::to_string(im.projection) + ", " + placement;
            }
            alpha = name + ".a * " + scalar(im.opacity);
            const bool bottom = layers.empty() && base == default_look;
            look_call = "imageLook(" + look_call + ", " + name + ".rgb, " + (bottom ? alpha : "1.0") + ")";
         }
      }
      std::string bump = "vec3(0.0)";
      surface.info = layer_info;
      if (auto relief = bumpStatements(object, layer, i, surface, world_to_object))
      {
         // for Shadertoy, layers with the same relief share its height and slope, so its pattern is in the code only once
         static const std::regex layer_number(R"(\bbump_\d+)");
         const auto kind = forShadertoy() ? std::regex_replace(relief->statements, layer_number, "bump") : relief->statements;
         const auto [first, is_new] = reliefs.try_emplace(kind, *relief);
         infos += is_new ? relief->statements : std::string();
         reads_corners = reads_corners || relief->reads_corners;
         relief->height = first->second.height;
         relief->slope = first->second.slope;
         look_call = "bumpShadedLook(" + look_call + ", " + relief->height + ", " + relief->shade + ")";
         bump = relief->slope;
         has_bump = true;
         fits_table = fits_table && (relief->shade == floatLiteral(0.0f));
      }
      if (layers.empty() && (base == default_look))
      {
         base = look_call;
         base_bump = bump;
         continue;
      }
      const auto animated_amount = trackValue(object.id, layer_target + ".amount");
      std::string coverage =
         animated_amount ? ("clamp(" + *animated_amount + ".x, 0.0, 1.0)") : parameterValue(amount_spec, glm::vec3(layer.amount));
      LayerTable::Layer row{.material = plain_look, .amount = coverage, .has_relief = bump != "vec3(0.0)"};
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
         const auto arguments = makeCall(*mask_type, layer.mask, object.id, layer_target + ".mask").arguments;
         noteShapeSizes(*mask_type, arguments);
         std::string mask = entryFunctionName(*mask_type, "mask") + "(" + layer_info + arguments + ")";
         row.mask = mask;
         row.inverted = layer.invert_mask;
         fits_table = fits_table && !mask_type->reads_shape_normal;
         if (mask_type->reads_shape_normal)
         {
            // in the layer's space like its pattern; the bends of modifiers are left out, as for Box (by surface)
            const auto turn = world_to_object_code.empty() ? objectTurnCode(world_to_object) : ("mat3(" + world_to_object_code + ")");
            const auto normal = (layer.space == MaterialSpace::World) ? std::string("surface_normal")
                                                                      : ("transpose(inverse(" + turn + ")) * surface_normal");
            mask = "(wear_shape_normal = " + normal + ", " + mask + ")";
         }
         if (layer.invert_mask)
         {
            mask = "(1.0 - " + mask + ")";
         }
         coverage = "clamp(" + mask + ", 0.0, 1.0) * " + coverage;
      }
      layers.push_back({look_call, coverage, bump, row});
   }
   if (declared.empty())
   {
      info(MaterialSpace::FollowModifiers);
   }
   if (coordinates_here != no_surface_coordinates)
   {
      const auto here = "   SurfaceCoordinates coordinates = " + withPoint(surface.coordinates, warped_point) + ";\n";
      const auto in_loop = reads_corners && forShadertoy();
      infos.insert(coordinates_position, in_loop ? coordinatesAround(surface) : here);
   }
   std::string code = infos;
   code += "   Look look = " + base + ";\n";
   if (has_bump)
   {
      code += "   look_bump = " + base_bump + ";\n";
   }
   if (!layers.empty() && fits_table && (declared.size() == 1) && (reliefs.size() <= 1))
   {
      std::vector<LayerTable::Layer> rows;
      const auto name = (*declared.begin() == MaterialSpace::FollowModifiers) ? std::string("info") : info(*declared.begin());
      for (auto& layer : layers)
      {
         // the table's code knows the point as info
         for (auto* call : {&layer.row.mask, &layer.row.material})
         {
            if (const auto at = call->find("(" + name); at != std::string::npos)
            {
               call->replace(at + 1, name.size(), "info");
            }
         }
         rows.push_back(layer.row);
      }
      const auto first = _layers.add(rows);
      code += "   layers_first = " + std::to_string(first) + ";\n   layers_count = (abs(shape_d) < " + std::string(layer_reach_mm) +
              ") ? " + std::to_string(rows.size()) + " : 0;\n   layers_info = " + name + ";\n";
      if (!reliefs.empty())
      {
         code += "   layers_relief = " + reliefs.begin()->second.slope + ";\n";
      }
   }
   else if (!layers.empty())
   {
      code += "   if (abs(shape_d) < " + std::string(layer_reach_mm) + ")\n   {\n";
      for (const auto& layer : layers)
      {
         if (has_bump)
         {
            // the relief fades with the layer's cover like its colour does
            code += "      {\n         float cover = " + layer.coverage + ";\n         look = mixLooks(look, " + layer.look_call +
                    ", cover);\n         look_bump = mix(look_bump, " + layer.bump + ", cover);\n      }\n";
         }
         else
         {
            code += "      look = mixLooks(look, " + layer.look_call + ", " + layer.coverage + ");\n";
         }
      }
      code += "   }\n";
   }
   return code;
}

}  // namespace scenecode
