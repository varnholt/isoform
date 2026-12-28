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
   return (request.width >= min_width_mm) && (request.width <= max_width_mm) && std::isfinite(request.at.x) &&
          std::isfinite(request.at.y) && std::isfinite(request.angle_degrees) && std::isfinite(request.opacity);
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

int runDecal(const Arguments& arguments, const NodeLibrary& library)
{
   const DecalRequest& request = arguments.decal;
   if ((arguments.parts.size() != 1) || request.image.empty() || arguments.out.empty() || !isPlaceable(request))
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
   if (!hasSurfaceCoordinates(*part, library))
   {
      std::fprintf(stderr, "part %d gives no surface coordinates: add a Surface Map first (surface-map --mode box)\n", part->id);
      return exit_problems;
   }
   const auto bytes = readImage(request.image);
   if (!bytes)
   {
      std::fprintf(stderr, "cannot load %s: use PNG, JPEG or BMP up to 16 MiB\n", request.image.c_str());
      return exit_problems;
   }

   MaterialLayer layer;
   if (!part->material.empty())
   {
      // the decal shares the part's finish: printed on car paint, it is as glossy as the paint
      layer.look = part->material.front().look;
      layer.space = part->material.front().space;
   }
   else if (const NodeType* basic = library.find(plain_look))
   {
      // a part without material gets a plain base under the decal, so the decal does not become its base
      MaterialLayer base;
      base.setLook(*basic, library);
      part->material.push_back(base);
      layer.look = base.look;
   }
   layer.look.enabled = true;
   layer.image.bytes = bytes;
   layer.image.name = std::filesystem::path(request.image).filename().string();
   layer.image.projection = image_projection_surface;
   layer.image.part = request.surface_part;
   layer.image.width = request.width;
   layer.image.x = request.at.x;
   layer.image.y = request.at.y;
   layer.image.angle = request.angle_degrees;
   layer.image.opacity = std::clamp(request.opacity, 0.0f, 1.0f);
   layer.image.repeat = false;
   const std::string name = layer.image.name;
   part->material.push_back(std::move(layer));

   std::string error;
   if (!saveScene(arguments.out, loaded.scene, library, error))
   {
      std::fprintf(stderr, "%s\n", error.c_str());
      return exit_problems;
   }
   const auto index = static_cast<int>(part->material.size()) - 1;
   if (arguments.json_output)
   {
      std::cout << json{{"ok", true}, {"part", part->id}, {"layer", index}, {"surface_part", request.surface_part}}.dump(1) << "\n";
   }
   else
   {
      std::printf("decal %s on part %d, material layer %d\n", name.c_str(), part->id, index);
   }
   return EXIT_SUCCESS;
}
