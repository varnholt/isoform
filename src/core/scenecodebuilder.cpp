#include "core/scenecodebuilder.h"
#include "core/scenecodelists.h"

#include "core/bakedpicture.h"
#include "core/embeddedfiles.h"
#include "core/metricsizes.h"
#include "core/stackrules.h"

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
#include <iterator>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace scenecode
{

namespace
{
constexpr auto empty_surface = "Surface(1e9, vec3(0.0), 1.0, 0.0, vec3(0.0), 0.0, -1.0)";
constexpr auto matrix_size = 16;
constexpr auto short_precision = 6;                        // digits tried first, so typical values stay readable
constexpr auto full_precision = 9;                         // digits that always give back the same float
constexpr auto standard_category = "Standard Primitives";  // the shapes every viewport program can show

// with COST_VIEW defined, map() counts its evaluations per pixel for the viewport's cost view
constexpr auto cost_count = "#ifdef COST_VIEW\n   cost_calls[cost_stage]++;\n#endif\n";
constexpr auto lift_entry = "lift";
constexpr auto coordinates_entry = "coordinates";
// names the code gives a scene's sculpt volumes, their paint and its image layers (see volumeSampler and the image layers)
constexpr std::array<const char*, 3> per_scene_names{"volume_", "colors_", "layer_image_"};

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
         return {"prim", {"sdf", "lamp", "lampArea", "coordinates"}};
      case NodeKind::Modifier:
         // the lift is renamed per object, since each one calls its own profile
         return {
            "mod",
            {"warp",
             "adjust",
             "carve",
             "cutShare",
             "warp2d",
             "adjust2d",
             "near",
             "reliefShift",
             "reliefJoin",
             "coordinates",
             "copyCount",
             "copyPlace",
             "copiesBeyond"}
         };
      case NodeKind::Operation:
         return {"op", {"surround", "combine", "weight"}};
      case NodeKind::Profile:
         return {"prof", {"sdf2d"}};
      case NodeKind::Material:
         return {"mat", {"material"}};
      case NodeKind::Mask:
         return {"mask", {"mask"}};
      case NodeKind::Pattern:
         return {"pat", {"pattern"}};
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
      case NodeKind::Pattern:
         return "pattern";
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
   const std::regex definition(
      "\\b(float|int|vec2|vec3|Look|bool|SurfaceCoordinates|CopyPlace)(\\s+)" + std::string(entry) + "\\s*\\(([^)]*)\\)"
   );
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

std::string parameterList(const NodeType& type)
{
   std::vector<std::string> declarations;
   for (const auto& spec : type.parameters)
   {
      declarations.push_back(std::string(glslTypeName(spec.type)) + " " + spec.name);
   }
   if (type.has_copies)
   {
      declarations.push_back("int ground");
   }
   return joined(declarations);
}

}  // namespace

std::string withPoint(std::string code, const std::string& point)
{
   for (auto at = code.find("@P@"); at != std::string::npos; at = code.find("@P@", at + point.size()))
   {
      code.replace(at, 3, point);
   }
   return code;
}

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
   // the fewest digits that give back the same float
   auto precision = short_precision;
   do
   {
      std::snprintf(buffer, sizeof(buffer), "%.*g", precision, value);
      ++precision;
   } while ((precision <= full_precision) && (std::strtof(buffer, nullptr) != value));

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

std::string vec3Literal(const glm::vec3& value)
{
   return "vec3(" + floatLiteral(value.x) + ", " + floatLiteral(value.y) + ", " + floatLiteral(value.z) + ")";
}

SceneCodeBuilder::SceneCodeBuilder(
   const NodeLibrary& library,
   ParameterBinding binding,
   const ObjectBoundsMap* bounds,
   GroupLayout groups,
   const Animation* animation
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

std::string SceneCodeBuilder::surfaceCode() const
{
   auto code = embeddedText("shaders/surface.glsl", _form);
   if (_uses_coordinates)
   {
      // the SurfaceInfo with coordinates replaces the plain one
      const auto start = code.find("struct SurfaceInfo\n");
      const auto end = code.find("};\n", start);
      if ((start != std::string::npos) && (end != std::string::npos))
      {
         code.replace(start, end + 3 - start, embeddedText("shaders/surface_coordinates.glsl"));
      }
      if (_uses_part_fixes)
      {
         code += "\n" + embeddedText("shaders/surface_part_fixes.glsl");
      }
   }
   return code;
}

bool SceneCodeBuilder::readsSurfaceCoordinates(const SceneObject& object, bool with_modifiers) const
{
   const auto reads = [&](const NodeInstance& instance)
   {
      const auto* type = instance.type_id.empty() ? nullptr : _library.find(instance.type_id);
      return (type != nullptr) && type->reads_coordinates;
   };
   const auto layer_reads = [&](const MaterialLayer& layer)
   {
      const bool decal = layer.image.bytes && (layer.image.projection == image_projection_surface);
      const bool along_surface = layer.space == MaterialSpace::AlongSurface;
      return layer.look.enabled &&
             (decal || along_surface || reads(layer.look) || reads(layer.mask) || (!layer.bump.empty() && reads(layer.bump.pattern)));
   };
   const auto modifier_reads = [&](const NodeInstance& modifier)
   { return std::any_of(modifier.pattern.begin(), modifier.pattern.end(), reads); };
   return std::any_of(object.material.begin(), object.material.end(), layer_reads) ||
          (with_modifiers && std::any_of(object.modifiers.begin(), object.modifiers.end(), modifier_reads));
}

bool SceneCodeBuilder::sceneReadsSurfaceCoordinates(const SceneObject& object) const
{
   return readsSurfaceCoordinates(object, true) ||
          std::any_of(
             object.children.begin(), object.children.end(), [&](const SceneObject& child) { return sceneReadsSurfaceCoordinates(child); }
          );
}

GeneratedScene SceneCodeBuilder::build(const Scene& scene)
{
   _scene = &scene;
   const auto& root = scene.root();
   // The surface checker reads every shape's coordinates. Kept functions that pass them need SurfaceInfo to carry them
   // still, so removing the last part that reads them needs no new program.
   _uses_coordinates = _surface_check || sceneReadsSurfaceCoordinates(root) || ((_kept != nullptr) && _kept->surface_coordinates);
   const auto live = (_binding == ParameterBinding::Live);
   if (live)
   {
      // where the root group and the lights start in P[], so neither is written into the code
      _parameters.insert(_parameters.end(), {0.0f, 0.0f});
   }
   _has_heaps = holdsHeap(root);
   auto root_call = emitObject(root, CullContext{});
   if (_standard_shapes)
   {
      emitStandardShapes();
   }
   if (_kept != nullptr)
   {
      addKeptCode();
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
   if (scene.picture.sky.enabled)
   {
      lights.insert(lights.begin(), sunLight(scene.picture.sky));  // first, so it always casts shadows
   }
   limitShadowLights(lights);
   // before the animation code is put together: moving lights and lamps add tracks to it
   const auto lamp_code = lampCode(root);
   auto light_code = lightCode(lights);
   if (scene.picture.sky.enabled)
   {
      light_code += skyCode(scene.picture.sky);  // its values go right behind those of the lights
   }
   if (scene.picture.water.enabled)
   {
      light_code += waterCode(scene.picture.water);  // and these behind the sky's
   }
   std::string code;
   if (_binding == ParameterBinding::Live)
   {
      code += "layout(std430, binding = 0) readonly buffer SceneParameters\n{\n   float P[];\n};\n\n";
   }
   code +=
      "struct Surface\n{\n   float distance;\n   vec3 color;\n   float roughness;\n   float metallic;\n   vec3 emission;\n   "
      "float transmission;\n   float object_id;\n};\n\n";
   if (_uses_bump)
   {
      code += "#define SCENE_HAS_BUMP\n";
   }
   code += surfaceCode() + "\n";
   code += embeddedText("shaders/sdf.glsl") + "\n";
   if (!_images.empty() || _images_left_out)
   {
      code += imageCode();
   }
   _shows_one_look = root_included && root_call->one_record;
   code += preludeCode();
   code += pointListCode();
   code += animationCode();
   code += libraryCode();
   code += _volume_declarations;
   code += light_code;
   if (forShadertoy())
   {
      // shapes that share their code (shareShapes) are not called by their own functions any more
      std::erase_if(
         _definitions[Template::Shape],
         [&](const auto& shape) { return !_objects_code.contains(shape.first) && (!root_included || (root_call->function != shape.first)); }
      );
   }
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
   if (forShadertoy() && _has_heaps)
   {
      std::size_t most = 1;
      for (const auto id : _collecting_groups)
      {
         most = std::max(most, _heap_parts[id]);
      }
      const auto size = "[" + std::to_string(most) + "];\n";
      code += "// the parts of a heaped object: how far each is at this place, beside the point and above it\nfloat heap_parts" + size +
              "float heap_beside" + size + "float heap_above" + size + "\n";
   }
   code += _objects_code;
   if (_tables)
   {
      code += operationCode(kinds) + groupCode(kinds);
   }
   // skipped members measure their distance from the world point, which nested objects only see in local space
   const std::string remember_point =
      ((_bounds != nullptr) || (_binding == ParameterBinding::Live) || _has_heaps) ? "   world_point = p;\n" : "";
   code += "float map(vec3 p)\n{\n" + std::string(costLive() ? cost_count : "") + remember_point + "   return " +
           (root_included ? root_call->at("p") : std::string(empty_distance)) + ";\n}\n\n";
   code += root_included ? surfaceCode(root_call->at("p"), remember_point, kinds)
                         : ("Surface trackedSurface(float d)\n{\n   return " + std::string(empty_surface) +
                            ";\n}\n\nSurface mapSurface(vec3 p)\n{\n   return " + std::string(empty_surface) +
                            ";\n}\n\nfloat mapTransmission(vec3 p)\n{\n   return 0.0;\n}\n");

   code += lamp_code;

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
   if (_baked_texts.size() > safe_baked_texts)
   {
      _warnings.push_back("the texts are very long: the exported picture may stay blank on some graphics cards; shorten them or use fewer");
   }
   result.warnings = std::move(_warnings);
   result.volume_object_ids = std::move(_volume_ids);
   result.volumes = std::move(_volumes);
   result.animated = (_animation != nullptr);
   result.see_through = !_definitions[Template::Transmission].empty();
   result.shape_sizes = shapeSizes();
   result.surface_colors = std::move(_surface_colors);
   if (_standard_shapes)
   {
      result.kept = keptCode();
   }
   return result;
}

void SceneCodeBuilder::showSurfaceCheck()
{
   _surface_check = true;
}

void SceneCodeBuilder::writeForShadertoy()
{
   _form = ShaderForm::Shadertoy;
}

bool SceneCodeBuilder::showsOneLook() const
{
   return _shows_one_look;
}

void SceneCodeBuilder::writeOneRecord()
{
   writeForShadertoy();
   _one_record = true;
}

// the statement that records the shape for its look, with @P@ for the point it was evaluated at
std::string SceneCodeBuilder::trackShapeStatement(const std::string& distance) const
{
   return std::string(_one_record ? "   " : "   if (surface_tracking) ") + "trackShape(id, look, look_base, @P@, " + distance + ");\n";
}

bool SceneCodeBuilder::forShadertoy() const
{
   return _form == ShaderForm::Shadertoy;
}

bool SceneCodeBuilder::costLive() const
{
   return _binding == ParameterBinding::Live;
}

std::string SceneCodeBuilder::imageCode()
{
   std::string code = embeddedText("shaders/image_mapping.glsl") + "\n";
   if (_uses_decals)
   {
      code += embeddedText("shaders/image_decal.glsl") + "\n";
   }
   if (_binding == ParameterBinding::Live)
   {
      std::string samplers;
      for (std::size_t i = 0; i < _images.size(); ++i)
      {
         samplers += "layout(binding = " + std::to_string(i + 2) + ") uniform sampler2D layer_image_" + std::to_string(i) + ";\n";
      }
      return code + samplers;
   }
   std::vector<std::string> files;
   std::ranges::transform(_images, std::back_inserter(files), [](const auto& bytes) { return *bytes; });
   const auto pictures = bakedpicture::write(files, _image_names);
   _errors.insert(_errors.end(), pictures.left_out.begin(), pictures.left_out.end());
   _warnings.insert(_warnings.end(), pictures.notes.begin(), pictures.notes.end());
   // the same code reads the pictures in the shader: a number stands for the sampler
   constexpr std::array<std::pair<const char*, const char*>, 3> readers{
      {{"sampler2D img", "int img"}, {"textureSize(img, 0)", "pictureSize(img)"}, {"textureLod(img, uv, 0.0)", "pictureTexel(img, uv)"}}
   };
   for (const auto& [sampled, baked] : readers)
   {
      const std::string_view from(sampled);
      for (auto at = code.find(from); at != std::string::npos; at = code.find(from, at))
      {
         code.replace(at, from.size(), baked);
      }
   }
   return pictures.text + code;
}

std::string SceneCodeBuilder::preludeCode() const
{
   // the cost view's counters (COST_VIEW, see ViewportSettings::cost_stage)
   std::string code = costLive() ? embeddedText("shaders/costcounters.glsl") : std::string();
   if (_surface_check)
   {
      code += "#define SURFACE_CHECK\n";
   }
   // mapSurface() walks the same distance functions as map() with surface_tracking set: every shape records where it
   // was evaluated, and every group folds its members' records with the weights of their operations. The looks are only
   // computed afterwards, for the few shapes whose weight is left. A tree of whole surfaces, one per object, made the
   // viewport program of a big scene several times larger and slower to build.
   // A shape's record: its object id, its look function and where that reads its values, its weight, the point its look
   // sees and its own distance (material layers use it).
   auto tracking = embeddedText(_one_record ? "shaders/surfacerecord.glsl" : "shaders/surfacetracking.glsl", _form);
   if (usesCopies())
   {
      // each record also remembers the tint of the copy it was seen on
      tracking = std::regex_replace(
         tracking,
         std::regex("(float surface_slot_part\\[SURFACE_SLOTS\\];\n)"),
         "$1vec2 surface_slot_tint[SURFACE_SLOTS];\nvec2 copy_tint = vec2(0.0);  // of the copy evaluated now\n"
      );
      tracking = std::regex_replace(
         tracking, std::regex("(   surface_slot_part\\[i\\] = surface_part;\n)"), "$1   surface_slot_tint[i] = copy_tint;\n"
      );
      tracking = std::regex_replace(
         tracking,
         std::regex("(         surface_slot_part\\[n\\] = surface_slot_part\\[i\\];\n)"),
         "$1         surface_slot_tint[n] = surface_slot_tint[i];\n"
      );
      tracking = std::regex_replace(
         tracking,
         std::regex("(   surface_slot_part\\[to\\] = surface_slot_part\\[from\\];\n)"),
         "$1   surface_slot_tint[to] = surface_slot_tint[from];\n"
      );
   }
   code += tracking;
   if (!_layers.empty())
   {
      code += LayerTable::variables();
   }

   if ((_bounds != nullptr) || (_binding == ParameterBinding::Live) || _has_heaps)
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

bool SceneCodeBuilder::movesSurfaceFar(
   const SceneObject& object,
   const std::vector<NodeCall>& calls,
   const std::vector<NodeCall>& parent_calls
) const
{
   const bool is_group = object.kind == SceneObject::Kind::Group;
   if (!is_group && (object.material.size() < 2))
   {
      return false;
   }
   const auto moves_far = [](const NodeCall& call) { return call.type->carves || call.type->reads_pattern; };
   const auto is_worn = [&](const MaterialLayer& layer)
   {
      const NodeType* mask = layer.look.enabled ? _library.find(layer.mask.type_id) : nullptr;
      return (mask != nullptr) && mask->uses_wear_helpers;
   };
   const auto adjusts = [](const NodeCall& call) { return call.type->has_adjust; };
   return std::ranges::any_of(calls, moves_far) || std::ranges::any_of(parent_calls, moves_far) ||
          (!is_group && std::ranges::any_of(calls, adjusts) && std::ranges::any_of(object.material, is_worn));
}

std::string SceneCodeBuilder::libraryCode() const
{
   std::string code;
   static const std::regex metric_helper(R"(\bmetric[A-Z]\w*\()");
   static const std::regex machine_helper(R"(\bmachine[A-Z]\w*\()");
   static const std::regex rock_helper(R"(\brock[A-Z]\w*\()");
   const auto uses = [this](const std::regex& helper)
   { return std::ranges::any_of(_used_types, [&](const auto& used) { return std::regex_search(used.second->code, helper); }); };
   const bool machine = uses(machine_helper);
   if (machine || uses(metric_helper))  // the machine helpers build on the metric ones
   {
      code += metricSizesGlsl() + embeddedText("shaders/fasteners.glsl") + "\n";
   }
   if (machine)
   {
      code += embeddedText("shaders/machineparts.glsl") + "\n";
   }
   if (uses(rock_helper))
   {
      code += embeddedText("shaders/rock.glsl") + "\n";
   }
   if (std::ranges::any_of(_used_types, [](const auto& used) { return used.second->uses_wear_helpers; }))
   {
      const auto finds_sources = [](const auto& used) { return used.second->code.contains("wearSource("); };
      if (forShadertoy() && std::ranges::any_of(_used_types, finds_sources))
      {
         code += "#define SCENE_HAS_STREAKS\n";
      }
      code += embeddedText("shaders/wear.glsl", _form) + "\n";
   }
   if (std::ranges::any_of(_used_types, [](const auto& used) { return used.second->has_surround; }))
   {
      code += embeddedText("shaders/heapedground.glsl") + "\n";
   }
   for (const auto& [id, type] : _used_types)
   {
      const auto renamed = renamedCode(*type);
      if (renamed.empty())
      {
         continue;  // a node with nothing to add here, such as a Surface Map in a scene that reads no coordinates
      }
      code += "// " + std::string(kindName(type->kind)) + " " + id + "\n";
      code += renamed;
      if (code.back() != '\n')
      {
         code += '\n';
      }
      code += '\n';
   }
   return code;
}

std::string SceneCodeBuilder::entryFunctionName(const NodeType& type, const char* entry) const
{
   // registering here keeps names valid whatever order the caller's arguments are evaluated in
   markUsed(type);
   return std::string(entryNamesFor(type.kind).prefix) + "_" + _tokens.at(type.id) + "_" + entry;
}

std::string SceneCodeBuilder::renamedCode(const NodeType& type) const
{
   auto code = shaderForm(type.code, _form);
   if (type.kind == NodeKind::Material)
   {
      static const std::regex constructor(R"(\bLook\s*\()");
      code = std::regex_replace(code, constructor, "materialLook(");
   }
   if (type.has_lift)
   {
      // entries that call the profile are written per object with that call filled in; see profileEntryFunction
      for (const auto& [result, entry] : {std::pair("float", lift_entry), std::pair("SurfaceCoordinates", coordinates_entry)})
      {
         if (const auto span = functionSpan(code, result, entry))
         {
            code.erase(span->first, span->second - span->first);
         }
      }
   }
   if ((type.kind == NodeKind::Modifier) && type.has_coordinates && !type.has_warp && !type.has_adjust && !type.has_lift &&
       !_uses_coordinates)
   {
      // a Surface Map in a scene that reads no coordinates changes nothing, and its code needs their helpers
      return {};
   }
   if (type.has_coordinates && !_uses_coordinates)
   {
      // nothing reads them: the coordinates entry and its helpers (which sit between sdf and it) are left out, so the
      // code is the same as from a node file without them
      const auto sdf = functionSpan(code, "float", "sdf");
      const auto coordinates = functionSpan(code, "SurfaceCoordinates", "coordinates");
      if (sdf && coordinates && (sdf->second <= coordinates->first))
      {
         code.erase(sdf->second, coordinates->second - sdf->second);
      }
   }
   const auto parameters = parameterList(type);
   for (const auto* entry : entryNamesFor(type.kind).entries)
   {
      code = renameDefinition(code, entry, entryFunctionName(type, entry), parameters);
   }
   return code;
}

std::string SceneCodeBuilder::profileEntryFunction(
   const NodeType& type,
   const char* result,
   const char* entry,
   const std::string& name,
   const std::string& profile_name
) const
{
   const auto node_code = shaderForm(type.code, _form);
   const auto span = functionSpan(node_code, result, entry);
   if (!span)
   {
      return {};
   }
   // the entry passes on b, where the values its profile reads start (see slotIndex)
   const auto parameters = parameterList(type);
   const auto code = renameDefinition(
      node_code.substr(span->first, span->second - span->first), entry, name, parameters.empty() ? "int b" : parameters + ", int b"
   );
   return std::regex_replace(code, std::regex(std::string("\\b") + profile_function + "\\s*\\("), profile_name + "(b, ") + "\n\n";
}

void SceneCodeBuilder::addError(const SceneObject& object, const std::string& message)
{
   _errors.push_back("object \"" + object.name + "\" (id " + std::to_string(object.id) + "): " + message);
}

const NodeType* SceneCodeBuilder::resolve(const SceneObject& object, const NodeInstance& instance, NodeKind kind)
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
      case NodeKind::Pattern:
         has_entry = type->has_pattern;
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

void SceneCodeBuilder::markUsed(const NodeType& type) const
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

std::string SceneCodeBuilder::slotIndex(std::size_t index) const
{
   if (!_template_base)
   {
      return std::to_string(index);
   }
   return "b + " + std::to_string(index - *_template_base);
}

std::string SceneCodeBuilder::number(float value)
{
   if (_binding == ParameterBinding::Baked)
   {
      return floatLiteral(value);
   }
   const auto index = _parameters.size();
   _parameters.push_back(value);
   return "P[" + slotIndex(index) + "]";
}

std::string SceneCodeBuilder::vector3(const glm::vec3& value)
{
   const auto x = number(value.x);
   const auto y = number(value.y);
   const auto z = number(value.z);
   return "vec3(" + x + ", " + y + ", " + z + ")";
}

std::string SceneCodeBuilder::parameterValue(const ParameterSpec& spec, glm::vec3 value)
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

NodeCall SceneCodeBuilder::makeCall(
   const NodeType& type,
   const NodeInstance& instance,
   int object_id,
   const std::string& node,
   BallListLayout layout
)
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
         call.arguments += ", " + textList(textPieces(type, instance));
         continue;
      }
      if (spec.type == ParameterType::Balls)
      {
         call.arguments += ", " + ballList(instance.balls, object_id, layout);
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
   if (type.has_copies)
   {
      call.arguments += ", " + groundList(instance.ground);
   }
   return call;
}

std::string SceneCodeBuilder::mat4Literal(const glm::mat4& matrix)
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

std::string SceneCodeBuilder::localPoint(const SceneObject& object)
{
   if (transformAnimated(object))
   {
      return "(" + animatedInverse(object) + " * vec4(p, 1.0)).xyz";
   }
   return transformedPoint(glm::inverse(object.transform.toParent()), "p");
}

std::string SceneCodeBuilder::liveMatrix(const glm::mat4& inverse)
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

std::string SceneCodeBuilder::transformedPoint(const glm::mat4& inverse, const std::string& point)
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

std::optional<std::string> SceneCodeBuilder::scaleFactor(const SceneObject& object)
{
   if (const auto animated = trackValue(object.id, "scale"))
   {
      const auto name = "anim_scale_" + std::to_string(object.id);
      if (_declared_scales.insert(object.id).second)
      {
         _animation_globals += "float " + name + ";\n";
         _animate_derived += "   " + name + " = min(abs(" + *animated + ".x), min(abs(" + *animated + ".y), abs(" + *animated + ".z)));\n";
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

std::vector<std::string> SceneCodeBuilder::warpChain(
   const std::vector<NodeCall>& calls,
   const char* warp,
   const char* point_type,
   const std::string& top,
   std::string& statements,
   const std::string& prefix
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

std::vector<std::string>
SceneCodeBuilder::parentWarps(const SceneObject& object, const std::vector<NodeCall>& calls, std::string& statements)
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

bool SceneCodeBuilder::usesCopies() const
{
   return std::ranges::any_of(_used_types, [](const auto& used) { return used.second->has_copies; });
}

std::string SceneCodeBuilder::copiesLoop(
   const std::vector<NodeCall>& calls,
   std::size_t at,
   const std::string& evaluation,
   const std::vector<GroupMember>& members,
   bool distance_only
)
{
   const std::string point = "@P@";
   const auto& copies = calls[at];
   const std::vector<NodeCall> below(calls.begin(), calls.begin() + static_cast<std::ptrdiff_t>(at));
   std::string body;
   const auto levels = warpChain(below, "warp", "vec3", "place.point", body, "q");
   const auto is_shape = !evaluation.empty();
   const auto original = is_shape ? ("   c = " + evaluation + ";\n") : pickedMember(members, "@P@");
   const auto tracking = (is_shape && !distance_only) ? trackShapeStatement("c") : std::string();
   const std::string keep_nearer = (is_shape && !distance_only && forShadertoy())
                                      ? "trackNearer(first, start, d, c, nearest_id)"
                                      : "trackMember(first, start, d, c, (c < d) ? 1.0 : 0.0, nearest_id)";
   const auto unmoved = "   float d = 0.0;\n   {\n   float c = 0.0;\n" + original + "   d = c;\n   }\n";
   body += "   float c = 0.0;\n" + withPoint(original + tracking, levels[0]) + adjustChain(below, "adjust", levels, "c", unmoved);
   // a heap that lies on the copies needs what the nearest one found, not the last one looked at
   const std::string start_shortening = _has_heaps ? "   float shortening = 1.0;\n" : "";
   const std::string reset_shortening = _has_heaps ? "   distance_shortening = 1.0;\n" : "";
   const std::string keep_shortening = _has_heaps ? "      shortening = distance_shortening;\n" : "";
   const std::string end_shortening = _has_heaps ? "   distance_shortening = shortening;\n" : "";
   return "   float d = " + entryFunctionName(*copies.type, "copiesBeyond") + "(" + point + copies.arguments +
          ");\n"
          "   int first = surface_slot_count;\n"
          "   float nearest_id = -1.0;\n"
          "   vec2 tint = copy_tint;\n" +
          start_shortening + "   int copies = " + entryFunctionName(*copies.type, "copyCount") + "(" + point + copies.arguments +
          ");\n"
          "   for (int k = 0; k < copies; k++)\n"
          "   {\n"
          "   CopyPlace place = " +
          entryFunctionName(*copies.type, "copyPlace") + "(" + point + ", k, d" + copies.arguments +
          ");\n"
          "   if (place.size <= 0.0)\n"
          "   {\n"
          "      continue;\n"
          "   }\n"
          "   copy_tint = tint + place.tint;\n"
          "   int start = surface_slot_count;\n" +
          reset_shortening + body +
          "   c *= place.size;\n"
          "   if (surface_tracking)\n"
          "   {\n"
          "      " +
          keep_nearer +
          ";\n"
          "   }\n"
          "   if (c < d)\n"
          "   {\n"
          "      d = c;\n"
          "      nearest_id = surface_id;\n" +
          keep_shortening +
          "   }\n"
          "   }\n"
          "   copy_tint = tint;\n" +
          end_shortening + "   surface_id = nearest_id;\n";
}

std::string SceneCodeBuilder::adjustChain(
   const std::vector<NodeCall>& calls,
   const char* adjust,
   const std::vector<std::string>& levels,
   const std::string& target,
   const std::string& unmoved
) const
{
   std::string statements;
   const auto carves = [&](std::size_t i) { return (std::string(adjust) == "adjust") && (i < calls.size()) && calls[i].type->carves; };
   const auto limits = [&](std::size_t i) { return (std::string(adjust) == "adjust") && (i < calls.size()) && calls[i].type->limits_cuts; };
   for (std::size_t i = 0; i < calls.size(); ++i)
   {
      if (carves(i) || limits(i))
      {
         // Neighbouring cuts work on the distance as it is, so each one goes as deep as it says. It is made safe once,
         // after the last of them; as nothing is added, the distance before the cuts stays a safe step.
         statements += "   {\n      float uncut = " + target + ";\n      float steepness = 1.0;\n";
         auto limited = false;
         for (; carves(i) || limits(i); ++i)
         {
            if (limits(i))
            {
               const auto share =
                  entryFunctionName(*calls[i].type, "cutShare") + "(" + levels[i + 1] + ", share_steepness" + calls[i].arguments + ")";
               const auto joins_previous = limited && limits(i - 1);
               statements += limited ? "" : "      float share;\n      float share_steepness;\n";
               statements += joins_previous ? "" : "      share = 1.0;\n      share_steepness = 0.0;\n";
               statements += "      share *= " + share + ";\n";
               limited = true;
               continue;
            }
            const auto carve = [&](const std::string& steepness)
            {
               return target + " = " + entryFunctionName(*calls[i].type, "carve") + "(" + target + ", " + levels[i + 1] + ", " + steepness +
                      calls[i].arguments + ");\n";
            };
            if (!limited)
            {
               statements += "      " + carve("steepness");
               continue;
            }
            // the cut fades out with its share, and that fading is a slope of its own
            statements +=
               "      if (share > 0.0)\n      {\n         float before = " + target + ";\n         float cut_steepness = steepness;\n";
            statements += "         " + carve("cut_steepness");
            statements += "         float cut = " + target + " - before;\n         " + target + " = before + share * cut;\n";
            statements += "         steepness = mix(steepness, cut_steepness, share) + abs(cut) * share_steepness;\n      }\n";
         }
         --i;
         statements += "      " + target + " = max(uncut, " + target + " / steepness);\n   }\n";
         continue;
      }
      const auto adjusts = (std::string(adjust) == "adjust") ? calls[i].type->has_adjust : calls[i].type->has_adjust2d;
      if (adjusts && calls[i].type->reads_pattern)
      {
         // the pattern costs most, so it is only read where it can still move the surface
         const auto pattern = withPoint(calls[i].pattern, levels[i + 1]);
         const auto one_sided = calls[i].type->moves_one_side && !unmoved.empty();
         statements += "   {\n      float height = 0.0;\n      if (" + entryFunctionName(*calls[i].type, "near") + "(" + target +
                       calls[i].arguments + "))\n      {\n" + (one_sided ? "         relief_facing = vec3(0.0);\n" : "") +
                       "         height = clamp(" + pattern + ", 0.0, 1.0);\n" +
                       (one_sided ? oneSidedRelief(calls, i, levels[i + 1], target, unmoved) : std::string()) + "      }\n      " + target +
                       " = " + entryFunctionName(*calls[i].type, adjust) + "(" + target + ", " + levels[i + 1] + ", height" +
                       calls[i].arguments + ");\n   }\n";
      }
      else if (adjusts)
      {
         statements += "   " + target + " = " + entryFunctionName(*calls[i].type, adjust) + "(" + target + ", " + levels[i + 1] +
                       calls[i].arguments + ");\n";
      }
   }
   return statements;
}

std::string SceneCodeBuilder::oneSidedRelief(
   const std::vector<NodeCall>& calls,
   std::size_t index,
   const std::string& point,
   const std::string& target,
   const std::string& unmoved
) const
{
   const auto& call = calls[index];
   const std::vector<NodeCall> below(calls.begin(), calls.begin() + static_cast<std::ptrdiff_t>(index));
   // the names hide those of the surrounding code; every modifier has its own prefix, so no point is set from itself
   const auto prefix = "m" + std::to_string(index) + "_";
   std::string again;
   const auto levels = warpChain(below, "warp", "vec3", point + " + shift", again, prefix);
   again += withPoint(unmoved, levels[0]) + adjustChain(below, "adjust", levels, "d", unmoved);
   // the second reading must not count as another shape at this point
   return "         vec3 shift = " + entryFunctionName(*call.type, "reliefShift") + "(height, relief_facing" + call.arguments +
          ");\n         if (shift != vec3(0.0))\n         {\n            float moved;\n            bool tracking = surface_tracking;\n"
          "            surface_tracking = false;\n            {\n" +
          again + "            moved = d;\n            }\n            surface_tracking = tracking;\n            " + target + " = " +
          entryFunctionName(*call.type, "reliefJoin") + "(" + target + ", moved" + call.arguments +
          ");\n            height = 0.0;\n         }\n";
}

std::string SceneCodeBuilder::emitProfile(const SceneObject& object, const NodeType& profile, const std::vector<NodeCall>& calls_2d)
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
   return profile_name;
}

std::string SceneCodeBuilder::emitProfileEntry(const NodeType& lift, const char* result, const char* entry, const std::string& profile_name)
{
   const auto name = templateName((std::string(entry) + "_").c_str(), lift.id + " " + profile_name);
   _definitions[Template::Lift].try_emplace(name, profileEntryFunction(lift, result, entry, name, profile_name));
   return name;
}

std::string SceneCodeBuilder::liftCoordinatesCode(const SceneObject& object, const NodeType& profile)
{
   const auto lift_index = liftIndex(object, _library);
   const auto* lift = (lift_index >= 0) ? _library.find(object.modifiers[static_cast<std::size_t>(lift_index)].type_id) : nullptr;
   if ((lift == nullptr) || !lift->has_coordinates)
   {
      return no_surface_coordinates;
   }
   // the profile's values are written once more, for the look that calls this
   const auto values_start = slotIndex(_parameters.size());
   const auto outer_base = std::exchange(_template_base, _parameters.size());
   std::vector<NodeCall> calls_2d;
   const auto target = [](int index) { return "modifier." + std::to_string(index); };
   for (auto i = 0; i < lift_index; ++i)
   {
      const auto& modifier = object.modifiers[static_cast<std::size_t>(i)];
      const auto* type = modifier.enabled ? _library.find(modifier.type_id) : nullptr;
      if (type != nullptr)
      {
         calls_2d.push_back(makeCall(*type, modifier, object.id, target(i)));
      }
   }
   const auto profile_name = emitProfile(object, profile, calls_2d);
   _template_base = outer_base;
   const auto name = emitProfileEntry(*lift, "SurfaceCoordinates", coordinates_entry, profile_name);
   const auto& modifier = object.modifiers[static_cast<std::size_t>(lift_index)];
   return name + "(@P@, " + no_surface_coordinates + makeCall(*lift, modifier, object.id, target(lift_index)).arguments + ", " +
          values_start + ")";
}

std::optional<ObjectCall> SceneCodeBuilder::emitObject(const SceneObject& object, const CullContext& parent_context, bool distance_only)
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
      // a modifier that only lays out surface coordinates (Surface Map) leaves the distance alone; looks call it
      const auto changes_distance =
         type->has_warp || type->has_copies || type->has_adjust || type->has_warp2d || type->has_adjust2d || type->has_lift;
      if (changes_distance)
      {
         modifiers.emplace_back(type, &modifier);
      }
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
      const auto below_copies = _below_copies;
      _below_copies = below_copies || std::ranges::any_of(modifiers, [](const auto& modifier) { return modifier.first->has_copies; });
      members = emitMembers(object, memberContext(object, modifiers, parent_context));
      _below_copies = below_copies;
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
      if (type->reads_pattern)
      {
         // the pattern is read at the point in the object's space, as a bump's pattern is; it gets no normal
         const NodeType* pattern_type = instance->pattern.empty() ? nullptr : resolve(object, instance->pattern.front(), NodeKind::Pattern);
         if (pattern_type == nullptr)
         {
            continue;
         }
         const auto target = "modifier." + std::to_string(modifier_index) + ".pattern";
         const auto coordinates = pattern_type->reads_coordinates ? surfaceCoordinatesCode(object) : no_surface_coordinates;
         call.pattern = entryFunctionName(*pattern_type, "pattern") + "(SurfaceInfo(@P@, @P@, vec3(0.0)" +
                        coordinatesArgument(coordinates) + ")" +
                        makeCall(*pattern_type, instance->pattern.front(), object.id, target).arguments + ")";
      }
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
   // a modifier with copies evaluates everything below it once per copy; the modifiers above it see all copies as one
   const auto repeats = std::ranges::find_if(calls, [](const NodeCall& call) { return call.type->has_copies; });
   const auto copies_at = static_cast<std::size_t>(repeats - calls.begin());
   const auto has_copies = (repeats != calls.end());
   const std::vector<NodeCall> outer(has_copies ? repeats + 1 : calls.begin(), calls.end());
   const auto levels = warpChain(outer, "warp", "vec3", localPoint(object), points);

   std::string evaluation;  // the shape's distance without modifiers, with @P@ for the point
   if (is_shape)
   {
      if (is_volume)
      {
         const VoxelVolume& volume = *object.volume;
         evaluation = "sampledVolume(" + volume_name + ", @P@, " + vector3(volume.origin) + ", " + vector3(glm::vec3(volume.size)) + ", " +
                      number(volume.cell_size) + ")";
      }
      else if (is_profile)
      {
         const auto profile_name = emitProfile(object, *shape_type, calls_2d);
         evaluation = emitProfileEntry(*lift->type, "float", lift_entry, profile_name) + "(@P@" + lift->arguments + ", b)";
      }
      else
      {
         evaluation =
            entryFunctionName(*shape_type, "sdf") + "(@P@" + makeCall(*shape_type, object.shape, object.id, "shape").arguments + ")";
      }
   }
   // the statements that put the distance below the modifiers into d; reading it again never counts as another shape
   std::string unmoved;
   std::string tracking;
   if (has_copies)
   {
      unmoved = copiesLoop(calls, copies_at, is_shape ? evaluation : std::string(), members, distance_only);
   }
   else if (is_shape)
   {
      unmoved = "   float d = " + evaluation + ";\n";
      tracking = distance_only ? std::string() : trackShapeStatement("d");
   }
   else
   {
      const auto up = _has_heaps ? heapUp(world_to_object, world_to_object_code) : std::string();
      const auto unit = _has_heaps ? scaleFactor(object).value_or("1.0") : std::string();
      const bool collects_heaps = _collecting_groups.contains(object.id);
      _heap_parts[object.id] = members.size();
      if (_tables && _has_heaps)
      {
         const auto raises_ground = [](const GroupMember& member)
         { return (member.operation.type != nullptr) && member.operation.type->has_surround; };
         unmoved = heapedGroupLoop("@P@", up, unit, collects_heaps || std::ranges::any_of(members, raises_ground));
      }
      else
      {
         unmoved = _tables ? groupLoop("@P@") : groupBody(members, "@P@", up, collects_heaps && forShadertoy());
      }
      if (collects_heaps && !_tables)
      {
         _objects_code += heapsFunction(name, members, points, levels[0], up, unit);
      }
   }
   auto body = withPoint(unmoved + tracking, levels[0]);
   if (is_shape && costLive())
   {
      body.insert(0, costPartStart("id"));
   }

   body += adjustChain(outer, "adjust", levels, "d", unmoved);
   if (const auto factor = scaleFactor(object))
   {
      body += "   d *= " + *factor + ";\n";
   }
   body += adjustChain(parent_calls, "adjust", parent_levels, "d");
   if (!distance_only && movesSurfaceFar(object, calls, parent_calls))
   {
      // a cut or a pattern relief can lie out of the reach of the upper layers of the shapes it is made on
      body +=
         _one_record
            ? std::string("   trackMovedSurface(d);\n")
            : (std::string("   if (surface_tracking) trackMovedSurface(") + (is_shape ? "surface_slot_count - 1" : "first") + ", d);\n");
   }
   if (const auto floor = boxFloor(object, modifiers, parent_context))
   {
      body += raiseToFloor("d", *floor);
   }
   if (!is_shape && !_tables)
   {
      _objects_code += "float obj_" + name + "(vec3 p)\n{\n" + points + body + "   return d;\n}\n\n";
      ObjectCall call{"obj_" + name, ""};
      call.one_record = forShadertoy() && !has_copies && leavesOneRecord(members);
      return call;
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
   call.one_record = forShadertoy() && !has_copies && !distance_only;
   if (!distance_only)
   {
      const auto below_copies = _below_copies;
      _below_copies = below_copies || has_copies;
      std::tie(call.look, call.look_base) = emitLook(object, world_to_object, world_to_object_code, is_volume);
      _below_copies = below_copies;
   }
   call.arguments = ", " + std::to_string(call.base) + ", " + name + ", " + (call.look.empty() ? "-1" : kindPlaceholder(call.look)) + ", " +
                    std::to_string(call.look_base);
   return call;
}

void SceneCodeBuilder::keep(const KeptCode& kept)
{
   _kept = &kept;
}

void SceneCodeBuilder::addKeptCode()
{
   // functions kept from code whose SurfaceInfo had no surface coordinates make it with too few fields: the first part
   // that reads them needs a new program anyway
   if (_uses_coordinates && !_kept->surface_coordinates)
   {
      return;
   }
   const auto add = [](auto& to, const auto& from)
   {
      for (const auto& [name, definition] : from)
      {
         to.try_emplace(name, definition);
      }
   };
   add(_definitions[Template::Shape], _kept->shapes);
   add(_definitions[Template::Profile], _kept->profiles);
   add(_definitions[Template::Lift], _kept->lifts);
   add(_definitions[Template::Look], _kept->looks);
   add(_definitions[Template::Transmission], _kept->transmissions);
   add(_group_templates, _kept->groups);
   add(_operations, _kept->operations);
   add(_surrounds, _kept->surrounds);
   for (const auto& id : _kept->node_types)
   {
      if (const auto* type = _library.find(id))
      {
         markUsed(*type);
      }
   }
   _uses_point_lists = _uses_point_lists || _kept->point_lists;
   _uses_ball_lists = _uses_ball_lists || _kept->ball_lists;
   _deepest_group = std::max(_deepest_group, _kept->deepest_group);
}

KeptCode SceneCodeBuilder::keptCode() const
{
   // sculpt volumes and images are declared per scene, so a function that reads one cannot outlive it
   const auto keepable = [](const std::string& definition)
   {
      return std::none_of(
         per_scene_names.begin(), per_scene_names.end(), [&](const char* name) { return definition.find(name) != std::string::npos; }
      );
   };
   const auto copy = [&](auto& to, const auto& from)
   {
      for (const auto& [name, definition] : from)
      {
         if (keepable(definition))
         {
            to.emplace(name, definition);
         }
      }
   };
   KeptCode kept;
   copy(kept.shapes, _definitions[Template::Shape]);
   copy(kept.profiles, _definitions[Template::Profile]);
   copy(kept.lifts, _definitions[Template::Lift]);
   copy(kept.looks, _definitions[Template::Look]);
   copy(kept.transmissions, _definitions[Template::Transmission]);
   copy(kept.groups, _group_templates);
   kept.operations = _operations;
   kept.surrounds = _surrounds;
   for (const auto& [id, type] : _used_types)
   {
      kept.node_types.insert(id);
   }
   kept.point_lists = _uses_point_lists;
   kept.ball_lists = _uses_ball_lists;
   kept.surface_coordinates = _uses_coordinates;
   kept.deepest_group = _deepest_group;
   return kept;
}

void SceneCodeBuilder::emitStandardShapes()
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

}  // namespace scenecode
