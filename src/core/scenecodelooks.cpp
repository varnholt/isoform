#include "core/scenecodebuilder.h"

#include <glm/mat4x4.hpp>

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
}  // namespace

std::string SceneCodeBuilder::surfaceCode(
   const std::string& root_call,
   const std::string& remember_point,
   const std::map<std::string, int>& kinds
) const
{
   const auto dispatch = [&](const char* type, const char* name, const char* prefix, const std::string& fallback, Template which)
   {
      std::string cases;
      for (const auto& [look, code] : _definitions[which])
      {
         cases += "      case " + std::to_string(kinds.at(look)) + ":\n         return " + prefix + look + "(q, shape_d, b);\n";
      }
      return std::string(type) + " " + name + "(int look, int b, vec3 q, float shape_d)\n{\n" + switchCode("look", cases) + "   return " +
             fallback + ";\n}\n\n";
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
   const auto body = lookStatements(object, "q", world_to_object, world_to_object_code) +
                     (is_volume ? surfaceColorStatements(object, "q") : std::string());
   _template_base.reset();
   const auto name = templateName("look_", body);
   _definitions[Template::Look].try_emplace(name, "Look " + name + "(vec3 q, float shape_d, int b)\n{\n" + body + "   return look;\n}\n\n");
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
      _volume_declarations += sampled_volume_code;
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

std::string SceneCodeBuilder::lookStatements(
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
                     ", " + std::to_string(im.projection) + ", " + scalar(im.width) + ", " + scalar(im.angle) + ", vec2(" + scalar(im.x) +
                     ", " + scalar(im.y) + "), " + (im.repeat ? "true" : "false") + ");\n";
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

}  // namespace scenecode
