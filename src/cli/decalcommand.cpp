#include "cli/commandhelpers.h"
#include "cli/commands.h"
#include "core/scenejson.h"
#include "gpu/image.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

namespace
{
constexpr std::uintmax_t max_image_bytes = 16u * 1024u * 1024u;  // as the editor's image texture
constexpr auto plain_look = "basic";
// the widths a scene file accepts for a material image (see scenejson.cpp); others would save a file that cannot open
constexpr float min_width_mm = 0.001f;
constexpr float max_width_mm = 1000000.0f;

bool isPlaceable(const DecalRequest& request)
{
   const auto finite = [](const std::optional<float>& value) { return !value || std::isfinite(*value); };
   const bool width_ok = !request.width || ((*request.width >= min_width_mm) && (*request.width <= max_width_mm));
   const bool at_ok = !request.at || (std::isfinite(request.at->x) && std::isfinite(request.at->y));
   return width_ok && at_ok && finite(request.angle_degrees) && finite(request.opacity);
}

// the request's values on the image; those left out stay as they are
void place(const DecalRequest& request, ImageMapping& image)
{
   image.projection = request.projection.value_or(image.projection);
   image.repeat = request.repeat.value_or(image.repeat);
   image.part = request.surface_part.value_or(image.part);
   image.width = request.width.value_or(image.width);
   image.x = request.at ? request.at->x : image.x;
   image.y = request.at ? request.at->y : image.y;
   image.angle = request.angle_degrees.value_or(image.angle);
   image.opacity = std::clamp(request.opacity.value_or(image.opacity), 0.0f, 1.0f);
}

std::shared_ptr<const std::string> readImage(const std::string& path)
{
   std::error_code error;
   const auto size = std::filesystem::file_size(path, error);
   if (error || (size == 0) || (size > max_image_bytes))
   {
      return nullptr;
   }
   auto bytes = std::make_shared<std::string>(static_cast<std::size_t>(size), '\0');
   std::ifstream file(path, std::ios::binary);
   if (!file.read(bytes->data(), static_cast<std::streamsize>(size)) || decodePixels(*bytes).rgba.empty())
   {
      return nullptr;
   }
   return bytes;
}

/// whether the part's shape or one of its modifiers says how its surface is built
bool hasSurfaceCoordinates(const SceneObject& part, const NodeLibrary& library)
{
   const auto gives = [&](const NodeInstance& instance)
   {
      const NodeType* type = library.find(instance.type_id);
      return (type != nullptr) && type->has_coordinates;
   };
   return gives(part.shape) || std::any_of(part.modifiers.begin(), part.modifiers.end(), gives);
}
}  // namespace

namespace
{
// adds a material layer on top that shares the look of the part's base layer; returns its index
std::size_t addDecalLayer(SceneObject& part, const NodeLibrary& library)
{
   MaterialLayer layer;
   if (!part.material.empty())
   {
      // the decal shares the part's finish: printed on car paint, it is as glossy as the paint
      layer.look = part.material.front().look;
      layer.space = part.material.front().space;
   }
   else if (const NodeType* basic = library.find(plain_look))
   {
      // a part without material gets a plain base under the decal, so the decal does not become its base
      MaterialLayer base;
      base.setLook(*basic, library);
      part.material.push_back(base);
      layer.look = base.look;
   }
   layer.look.enabled = true;
   layer.image.projection = image_projection_surface;
   layer.image.repeat = false;
   part.material.push_back(std::move(layer));
   return part.material.size() - 1;
}

void printResult(bool as_json, const SceneObject& part, int layer, bool removed)
{
   if (as_json)
   {
      json result{{"ok", true}, {"part", part.id}, {"layer", layer}, {"removed", removed}};
      if (!removed)
      {
         const ImageMapping& image = part.material[static_cast<std::size_t>(layer)].image;
         result["image"] = image.name;
         result["projection"] = image_projection_names.at(static_cast<std::size_t>(image.projection));
         result["surface_part"] = image.part;
         result["width"] = image.width;
         result["at"] = {image.x, image.y};
         result["angle"] = image.angle;
         result["opacity"] = image.opacity;
         result["repeat"] = image.repeat;
      }
      std::cout << result.dump(1) << "\n";
      return;
   }
   if (removed)
   {
      std::printf("removed the image of material layer %d on part %d\n", layer, part.id);
      return;
   }
   const auto& name = part.material[static_cast<std::size_t>(layer)].image.name;
   std::printf("decal %s on part %d, material layer %d\n", name.c_str(), part.id, layer);
}
}  // namespace

int runDecal(const Arguments& arguments, const NodeLibrary& library)
{
   const DecalRequest& request = arguments.decal;
   const bool adds = !request.layer;
   if ((arguments.parts.size() != 1) || arguments.out.empty() || !isPlaceable(request) || (adds && request.image.empty()) ||
       (adds && request.remove))
   {
      std::fprintf(stderr, "%s", usage_text);
      return exit_usage;
   }
   auto loaded = loadAndCheck(arguments.scene, library);
   if (!loaded.loaded)
   {
      printProblems(loaded.problems);
      return exit_problems;
   }
   SceneObject* part = loaded.scene.find(arguments.parts.front());
   if ((part == nullptr) || (part->kind != SceneObject::Kind::Shape))
   {
      std::fprintf(stderr, "no shape with id %d\n", arguments.parts.front());
      return exit_problems;
   }
   if (!adds && ((*request.layer >= static_cast<int>(part->material.size())) ||
                 !part->material[static_cast<std::size_t>(*request.layer)].image.bytes))
   {
      std::fprintf(stderr, "part %d has no material layer %d with an image\n", part->id, *request.layer);
      return exit_problems;
   }
   std::shared_ptr<const std::string> bytes;
   if (!request.image.empty())
   {
      bytes = readImage(request.image);
      if (!bytes)
      {
         std::fprintf(stderr, "cannot load %s: use PNG, JPEG or BMP up to 16 MiB\n", request.image.c_str());
         return exit_problems;
      }
   }

   std::string error;
   if (request.remove)
   {
      const auto index = static_cast<std::size_t>(*request.layer);
      if (index == 0)
      {
         part->material.front().image = {};  // the base layer stays, without its picture
      }
      else
      {
         part->material.erase(part->material.begin() + static_cast<std::ptrdiff_t>(index));
      }
      if (!saveToolScene(arguments.out, loaded.scene, library, error))
      {
         std::fprintf(stderr, "%s\n", error.c_str());
         return exit_problems;
      }
      printResult(arguments.json_output, *part, *request.layer, true);
      return EXIT_SUCCESS;
   }

   const int projection = request.projection.value_or(
      adds ? image_projection_surface : part->material[static_cast<std::size_t>(*request.layer)].image.projection
   );
   if ((projection == image_projection_surface) && !hasSurfaceCoordinates(*part, library))
   {
      std::fprintf(stderr, "part %d gives no surface coordinates: add a Surface Map first (surface-map --mode box)\n", part->id);
      return exit_problems;
   }
   const std::size_t index = adds ? addDecalLayer(*part, library) : static_cast<std::size_t>(*request.layer);
   ImageMapping& image = part->material[index].image;
   if (bytes)
   {
      image.bytes = bytes;
      image.name = std::filesystem::path(request.image).filename().string();
   }
   place(request, image);

   if (!saveToolScene(arguments.out, loaded.scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   printResult(arguments.json_output, *part, static_cast<int>(index), false);
   return EXIT_SUCCESS;
}
