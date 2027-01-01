/// Draws the pictures on the tiles of the Create and Parts panels: one per shape that comes with Isoform, without
/// colours, so one picture serves every icon style. Only those whose shape changed are drawn again.
/// usage: make_tiles <source folder> [all]

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <thread>

#include "gpu/glversion.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "core/filepaths.h"
#include "core/nodelibrary.h"
#include "core/tilesubject.h"
#include "gpu/gl.h"
#include "gpu/partpreview.h"

namespace
{
namespace fs = std::filesystem;

void writePicture(const fs::path& path, const iconpicture::Picture& picture)
{
   const auto greys = iconpicture::toGreys(picture);
   std::ofstream file(path, std::ios::binary);
   const auto append = [](void* target, void* data, int size)
   { static_cast<std::ofstream*>(target)->write(static_cast<char*>(data), size); };
   stbi_write_png_compression_level = 64;
   if ((stbi_write_png_to_func(append, &file, picture.size, picture.size, 1, greys.data(), picture.size) == 0) || !file)
   {
      throw std::runtime_error("cannot write " + pathToUtf8(path));
   }
}

iconpicture::Picture draw(PartPreview& preview, const TileSubject& subject, const NodeLibrary& library)
{
   constexpr auto longest = std::chrono::seconds(60);
   const auto started = std::chrono::steady_clock::now();
   preview.start(subject, library);
   auto done = preview.poll(library);
   while (!done && (std::chrono::steady_clock::now() - started < longest))
   {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      done = preview.poll(library);
   }
   if (!done.value_or(false))
   {
      throw std::runtime_error(subject.id + " cannot be drawn: " + (done ? preview.error() : "it takes too long"));
   }
   return iconpicture::cropped(preview.picture());
}

void makeTiles(const fs::path& source, bool all)
{
   NodeLibrary library;
   library.loadEmbedded();
   const auto subjects = tilesubject::shipped(library, source / "resources/icons");
   if (!subjects)
   {
      throw std::runtime_error(subjects.error());
   }
   std::map<std::string, std::string> keys;
   if (std::ifstream file(source / tilesubject::keys_path); file)
   {
      keys = nlohmann::json::parse(file).get<std::map<std::string, std::string>>();
   }
   PartPreview preview;
   std::string error;
   if (!preview.initialize(error))
   {
      throw std::runtime_error(error);
   }
   fs::create_directories((source / tilesubject::keys_path).parent_path());
   int drawn = 0;
   int failed = 0;
   std::map<std::string, std::string> now;
   for (const auto& subject : *subjects)
   {
      const auto path = source / tilesubject::picturePath(subject.id);
      now[subject.id] = subject.key;
      const auto kept = keys.find(subject.id);
      if (!all && (kept != keys.end()) && (kept->second == subject.key) && fs::exists(path))
      {
         continue;
      }
      try
      {
         writePicture(path, draw(preview, subject, library));
         std::printf("%s\n", subject.id.c_str());
         ++drawn;
      }
      catch (const std::exception& problem)
      {
         // the others are drawn all the same; without its key this one is tried again next time
         std::fprintf(stderr, "make_tiles: %s\n", problem.what());
         now.erase(subject.id);
         ++failed;
      }
   }
   for (const auto& [id, key] : keys)
   {
      if (std::ranges::none_of(*subjects, [&](const TileSubject& subject) { return subject.id == id; }))
      {
         fs::remove(source / tilesubject::picturePath(id));
      }
   }
   std::ofstream file(source / tilesubject::keys_path, std::ios::binary);
   file << nlohmann::json(now).dump(1) << '\n';
   if (!file)
   {
      throw std::runtime_error("cannot write the keys");
   }
   std::printf("%d of %zu pictures drawn\n", drawn, subjects->size());
   if (failed > 0)
   {
      throw std::runtime_error(std::to_string(failed) + " failed");
   }
}
}  // namespace

int main(int argc, char** argv)
{
   if (argc < 2)
   {
      std::fprintf(stderr, "usage: make_tiles <source folder> [all]\n");
      return EXIT_FAILURE;
   }
   if (glfwInit() == GLFW_FALSE)
   {
      std::fprintf(stderr, "GLFW could not start\n");
      return EXIT_FAILURE;
   }
   glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
   glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, glversion::major());
   glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, glversion::minor());
   glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
   glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
   auto* window = glfwCreateWindow(64, 64, "tiles", nullptr, nullptr);
   int result = EXIT_SUCCESS;
   try
   {
      if (window == nullptr)
      {
         throw std::runtime_error("no OpenGL context");
      }
      glfwMakeContextCurrent(window);
      if (std::string missing; !loadGlFunctions(missing))
      {
         throw std::runtime_error("missing OpenGL functions: " + missing);
      }
      makeTiles(pathFromUtf8(argv[1]), (argc > 2) && (std::string(argv[2]) == "all"));
   }
   catch (const std::exception& error)
   {
      std::fprintf(stderr, "make_tiles: %s\n", error.what());
      result = EXIT_FAILURE;
   }
   glfwTerminate();
   return result;
}
