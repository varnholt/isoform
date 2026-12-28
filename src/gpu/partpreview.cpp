#include "gpu/partpreview.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <iterator>
#include <limits>

#include "core/embeddedfiles.h"
#include "core/partobject.h"
#include "core/revolvemesh.h"
#include "core/shadergenerator.h"
#include "gpu/gl.h"
#include "gpu/programbinarycache.h"
#include "gpu/texturepixels.h"

namespace
{
constexpr float field_of_view_degrees = 24.0f;
constexpr float margin = 1.06f;
constexpr float lean_degrees = 38.0f;  // a long part leans, so it fills the square picture
const glm::vec3 view_direction{0.45f, -1.0f, 0.75f};

struct Staged
{
   Scene scene;
   ViewportCamera camera;
};

/// \brief a camera that looks from the usual side and just holds all points.
ViewportCamera frame(const std::vector<glm::vec3>& points)
{
   const auto toward = glm::normalize(view_direction);
   const auto turn = glm::mat3(glm::lookAt(toward, glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f)));
   glm::vec3 low(std::numeric_limits<float>::max());
   glm::vec3 high(std::numeric_limits<float>::lowest());
   for (const auto& point : points)
   {
      low = glm::min(low, turn * point);
      high = glm::max(high, turn * point);
   }
   const auto centre = glm::transpose(turn) * (0.5f * (low + high));
   const auto size = high - low;
   const float half = 0.5f * margin * std::max(size.x, size.y);
   const float distance = half / std::tan(glm::radians(0.5f * field_of_view_degrees)) + 0.5f * size.z;
   ViewportCamera camera;
   camera.position = centre + distance * toward;
   camera.view = glm::lookAt(camera.position, centre, glm::vec3(0.0f, 0.0f, 1.0f));
   camera.projection = glm::perspective(glm::radians(field_of_view_degrees), 1.0f, 0.05f * distance, 10.0f * distance);
   return camera;
}

std::optional<Staged> stage(const NodeLibrary& library, const NodeType& part)
{
   const auto* operation = library.find("union");
   if (operation == nullptr)
   {
      return std::nullopt;
   }
   Staged staged;
   auto object = staged.scene.makeShape(part, *operation);
   dressPart(object, library);
   std::vector<glm::vec3> points;
   if (const auto mesh = profileMesh(object, 48))
   {
      points = mesh->positions;
   }
   else
   {
      // a part without a planned mesh, such as one of the user's own: assume the size of a default primitive
      constexpr float reach = 14.0f;
      points = {glm::vec3(-reach, -reach, 0.0f), glm::vec3(reach, reach, 1.5f * reach)};
   }
   glm::vec3 low = points.front();
   glm::vec3 high = points.front();
   for (const auto& point : points)
   {
      low = glm::min(low, point);
      high = glm::max(high, point);
   }
   if ((high.z - low.z) > 1.3f * std::max(high.x - low.x, high.y - low.y))
   {
      object.transform.rotation_degrees = {0.0f, lean_degrees, 0.0f};
   }
   const auto place = object.transform.toParent();
   for (auto& point : points)
   {
      point = glm::vec3(place * glm::vec4(point, 1.0f));
   }
   staged.camera = frame(points);
   staged.scene.insert(std::move(object), 0, 0);
   return staged;
}

/// \brief FNV-1a, 64 bit: the same on every start and every system.
struct Hash
{
   std::uint64_t value = 14695981039346656037ull;

   void add(const void* data, std::size_t size)
   {
      const auto* bytes = static_cast<const unsigned char*>(data);
      for (std::size_t i = 0; i < size; ++i)
      {
         value = (value ^ bytes[i]) * 1099511628211ull;
      }
   }
};

std::string keyOf(const GeneratedScene& scene, const ViewportCamera& camera)
{
   Hash hash;
   hash.add(scene.code.data(), scene.code.size());
   hash.add(scene.parameters.data(), scene.parameters.size() * sizeof(float));
   for (const char* file : {"shaders/shading.glsl", "shaders/viewport.glsl"})
   {
      const auto text = embeddedText(file);
      hash.add(text.data(), text.size());
   }
   hash.add(&camera.view, sizeof(camera.view));
   hash.add(&camera.projection, sizeof(camera.projection));
   char text[17];
   std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(hash.value));
   return text;
}

constexpr std::size_t picture_bytes = static_cast<std::size_t>(PartPreview::pixels) * PartPreview::pixels * 4;

std::vector<unsigned char> readPicture(const std::filesystem::path& path)
{
   std::ifstream file(path, std::ios::binary);
   std::vector<unsigned char> rgba((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
   return (rgba.size() == picture_bytes) ? rgba : std::vector<unsigned char>();
}

/// \brief writes beside the target first, so a second running Isoform never reads half a picture. A failure only costs
/// drawing the picture again at the next start.
void writePicture(const std::filesystem::path& path, const std::vector<unsigned char>& rgba)
{
   std::error_code error;
   std::filesystem::create_directories(path.parent_path(), error);
   auto partial = path;
   partial += ".part";
   {
      std::ofstream file(partial, std::ios::binary);
      file.write(reinterpret_cast<const char*>(rgba.data()), static_cast<std::streamsize>(rgba.size()));
      if (!file)
      {
         return;
      }
   }
   std::filesystem::rename(partial, path, error);
}

/// \brief removes the part's earlier pictures: files named like the kept one except for the key.
void removeOlder(const std::filesystem::path& kept, const std::string& part_id)
{
   std::error_code error;
   const auto name = kept.filename().string();
   std::vector<std::filesystem::path> older;
   for (std::filesystem::directory_iterator it(kept.parent_path(), error), end; !error && (it != end); it.increment(error))
   {
      const auto other = it->path().filename().string();
      if ((other != name) && (other.size() == name.size()) && other.starts_with(part_id + "_") && other.ends_with(".rgba"))
      {
         older.push_back(it->path());
      }
   }
   for (const auto& path : older)
   {
      std::filesystem::remove(path, error);
   }
}
}  // namespace

PartPreview::~PartPreview()
{
   clear();
}

std::filesystem::path PartPreview::userFolder()
{
#if defined(__EMSCRIPTEN__)
   return {};
#else
   const auto shaders = programbinarycache::userFolder();
   return shaders.empty() ? shaders : (shaders.parent_path() / "part_previews");
#endif
}

bool PartPreview::initialize(const std::filesystem::path& folder, std::string& error)
{
   _folder = folder;
   _ready = _renderer.initialize(error, true, ViewportRenderer::Output::MaterialBall);
   return _ready;
}

std::optional<unsigned int> PartPreview::poll(const NodeLibrary& library, const NodeType& part)
{
   if (!_ready)
   {
      return 0;
   }
   if (_pending != part.id)
   {
      const auto staged = stage(library, part);
      if (!staged)
      {
         return 0;
      }
      const auto scene = generateSceneCode(staged->scene, library, ParameterBinding::Live);
      _pending_file = _folder.empty() ? _folder : (_folder / (part.id + "_" + keyOf(scene, staged->camera) + ".rgba"));
      if (!_pending_file.empty())
      {
         if (const auto kept = readPicture(_pending_file); !kept.empty())
         {
            return keep(part.id, kept);
         }
      }
      if (!scene.errors.empty() || !_renderer.requestScene(scene, true))
      {
         return 0;
      }
      _camera = staged->camera;
      _pending = part.id;
   }
   const auto result = _renderer.pollScene();
   if (_renderer.sceneBuildProgress().building)
   {
      return std::nullopt;
   }
   _pending.clear();
   if (result && !*result)
   {
      return 0;
   }
   ViewportSettings settings;
   settings.show_grid = false;
   _renderer.render(pixels, pixels, _camera, settings);
   ++_drawn;
   const auto rgba = readTextureRgba(_renderer.colorTexture(), pixels, pixels);
   if (!_pending_file.empty())
   {
      writePicture(_pending_file, rgba);
      removeOlder(_pending_file, part.id);
   }
   return keep(part.id, rgba);
}

unsigned int PartPreview::keep(const std::string& part_id, const std::vector<unsigned char>& rgba)
{
   GLuint& texture = _textures[part_id];
   if (texture == 0)
   {
      glCreateTextures(GL_TEXTURE_2D, 1, &texture);
      glTextureStorage2D(texture, 1, GL_RGBA8, pixels, pixels);
      glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
      glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
   }
   glTextureSubImage2D(texture, 0, 0, 0, pixels, pixels, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
   return texture;
}

unsigned int PartPreview::texture(const std::string& part_id) const
{
   const auto found = _textures.find(part_id);
   return (found != _textures.end()) ? found->second : 0;
}

int PartPreview::drawnCount() const
{
   return _drawn;
}

void PartPreview::clear()
{
   for (const auto& [id, texture] : _textures)
   {
      glDeleteTextures(1, &texture);
   }
   _textures.clear();
   _pending.clear();
}
