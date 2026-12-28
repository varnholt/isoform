#include "gpu/programbinarycache.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>

#include "gpu/gl.h"
#include "gpu/glversion.h"

namespace programbinarycache
{
namespace
{
// raise when the file layout or the way programs are built changes in a way the sources do not show
constexpr std::uint32_t cache_revision = 1;
constexpr std::array<char, 8> file_magic = {'I', 'S', 'O', 'P', 'B', 'I', 'N', '1'};
// enough for every program of several scenes; the oldest go first
constexpr std::size_t kept_programs = 256;
constexpr std::uint64_t fnv_prime = 0x100000001b3ULL;

std::mutex mutex;
std::filesystem::path cache_folder;
bool started_empty = false;
Key driver_key;
std::atomic<bool> enabled = false;
std::atomic<unsigned int> temp_counter = 0;

void mix(std::uint64_t& hash, std::string_view bytes)
{
   for (const auto byte : bytes)
   {
      hash = (hash ^ static_cast<unsigned char>(byte)) * fnv_prime;
   }
}

void mix(Key& key, std::string_view bytes)
{
   mix(key.first, bytes);
   // the second hash also takes the length, so the two do not fail together
   mix(key.second, bytes);
   mix(key.second, std::to_string(bytes.size()));
   mix(key.first, std::string_view("\x1f", 1));
}

std::string glText(GLenum name)
{
   const auto* text = reinterpret_cast<const char*>(glGetString(name));
   return (text != nullptr) ? text : "";
}

std::filesystem::path fileFor(const Key& key)
{
   std::array<char, 40> name{};
   std::snprintf(
      name.data(), name.size(), "%016llx%016llx", static_cast<unsigned long long>(key.first), static_cast<unsigned long long>(key.second)
   );
   std::lock_guard lock(mutex);
   return cache_folder / (std::string(name.data()) + ".bin");
}

struct Header
{
   std::array<char, 8> magic{};
   std::uint64_t first = 0;
   std::uint64_t second = 0;
   std::uint32_t format = 0;
   std::uint32_t length = 0;
};

// removes the least recently used binaries above the limit
void prune(const std::filesystem::path& folder)
{
   std::error_code error;
   std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> files;
   // stepped with error codes: a folder that cannot be read only skips the pruning
   for (std::filesystem::directory_iterator it(folder, error), end; !error && (it != end); it.increment(error))
   {
      if (it->path().extension() == ".bin")
      {
         files.emplace_back(it->last_write_time(error), it->path());
      }
   }
   if (files.size() <= kept_programs)
   {
      return;
   }
   std::sort(files.begin(), files.end());
   for (std::size_t i = 0; i < (files.size() - kept_programs); ++i)
   {
      std::filesystem::remove(files[i].second, error);
   }
}
}  // namespace

bool Key::isEmpty() const
{
   return (first == 0) && (second == 0);
}

std::filesystem::path userFolder()
{
   const auto from = [](const char* name) -> std::filesystem::path
   {
      const char* value = std::getenv(name);
      return ((value != nullptr) && (*value != '\0')) ? std::filesystem::path(value) : std::filesystem::path();
   };
#if defined(_WIN32)
   const auto base = from("LOCALAPPDATA");
   return base.empty() ? base : (base / "Isoform" / "shader_cache");
#elif defined(__APPLE__)
   const auto home = from("HOME");
   return home.empty() ? home : (home / "Library" / "Caches" / "Isoform" / "shader_cache");
#else
   if (const auto cache = from("XDG_CACHE_HOME"); !cache.empty())
   {
      return cache / "isoform" / "shader_cache";
   }
   const auto home = from("HOME");
   return home.empty() ? home : (home / ".cache" / "isoform" / "shader_cache");
#endif
}

void open(const std::filesystem::path& folder)
{
   std::string missing;
   if (folder.empty() || !loadGlFunctions(missing) || glversion::isPortable() || (programBinaryFunctions() == nullptr))
   {
      return;
   }
   Key key{0xcbf29ce484222325ULL, 0x84222325cbf29ce4ULL};
   mix(key, "isoform program binary " + std::to_string(cache_revision));
   mix(key, glText(GL_VENDOR));
   mix(key, glText(GL_RENDERER));
   mix(key, glText(GL_VERSION));
   std::lock_guard lock(mutex);
   cache_folder = folder;
   driver_key = key;
   enabled = true;
   std::error_code error;
   const auto first = std::filesystem::directory_iterator(folder, error);
   started_empty = error || (first == std::filesystem::directory_iterator());
}

bool startedEmpty()
{
   std::lock_guard lock(mutex);
   return enabled && started_empty;
}

Key start()
{
   if (!enabled)
   {
      return {};
   }
   std::lock_guard lock(mutex);
   return driver_key;
}

void addStage(Key& key, unsigned int type, const std::vector<std::string_view>& parts)
{
   if (key.isEmpty())
   {
      return;
   }
   mix(key, "stage " + std::to_string(type));
   for (const auto& part : parts)
   {
      mix(key.first, part);
      mix(key.second, part);
   }
   mix(key, "end");
}

void addFeedback(Key& key, const std::vector<const char*>& feedback)
{
   if (key.isEmpty())
   {
      return;
   }
   for (const auto* name : feedback)
   {
      mix(key, std::string("feedback ") + name);
   }
}

unsigned int load(const Key& key)
{
   const auto* functions = programBinaryFunctions();
   if (key.isEmpty() || (functions == nullptr))
   {
      return 0;
   }
   const auto path = fileFor(key);
   std::ifstream file(path, std::ios::binary);
   if (!file)
   {
      return 0;
   }
   Header header;
   file.read(reinterpret_cast<char*>(&header), sizeof(header));
   if (!file || (header.magic != file_magic) || (header.first != key.first) || (header.second != key.second) || (header.length == 0))
   {
      return 0;
   }
   std::vector<char> binary(header.length);
   file.read(binary.data(), static_cast<std::streamsize>(binary.size()));
   if (!file)
   {
      return 0;
   }
   file.close();

   const auto program = glCreateProgram();
   functions->load_binary(program, header.format, binary.data(), static_cast<GLsizei>(binary.size()));
   GLint linked = GL_FALSE;
   glGetProgramiv(program, GL_LINK_STATUS, &linked);
   std::error_code error;
   if (linked == GL_FALSE)
   {
      // a driver may reject a binary for reasons it does not tell, for example after an update with the same name
      glDeleteProgram(program);
      std::filesystem::remove(path, error);
      return 0;
   }
   // recently used binaries survive pruning
   std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now(), error);
   return program;
}

void prepare(const Key& key, unsigned int program)
{
   if (const auto* functions = programBinaryFunctions(); !key.isEmpty() && (functions != nullptr))
   {
      functions->parameter(program, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
   }
}

void store(const Key& key, unsigned int program)
{
   const auto* functions = programBinaryFunctions();
   if (key.isEmpty() || (functions == nullptr))
   {
      return;
   }
   GLint length = 0;
   glGetProgramiv(program, GL_PROGRAM_BINARY_LENGTH, &length);
   if (length <= 0)
   {
      return;
   }
   std::vector<char> binary(static_cast<std::size_t>(length));
   GLsizei written = 0;
   GLenum format = 0;
   functions->get_binary(program, length, &written, &format, binary.data());
   if (written <= 0)
   {
      return;
   }

   const auto path = fileFor(key);
   std::error_code error;
   std::filesystem::create_directories(path.parent_path(), error);
   // written under a name of its own and renamed, so a reader never sees half a file
   auto temp = path;
   temp += "." + std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id())) + "." + std::to_string(temp_counter++) + ".tmp";
   {
      std::ofstream file(temp, std::ios::binary | std::ios::trunc);
      Header header{file_magic, key.first, key.second, format, static_cast<std::uint32_t>(written)};
      file.write(reinterpret_cast<const char*>(&header), sizeof(header));
      file.write(binary.data(), written);
      if (!file)
      {
         file.close();
         std::filesystem::remove(temp, error);
         return;
      }
   }
   std::filesystem::rename(temp, path, error);
   if (error)
   {
      std::filesystem::remove(temp, error);
      return;
   }
   prune(path.parent_path());
}
}  // namespace programbinarycache
