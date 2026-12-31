#include "gpu/partpreview.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <iterator>
#include <utility>

#include "core/embeddedfiles.h"
#include "core/partobject.h"
#include "core/shadergenerator.h"
#include "gpu/gl.h"
#include "gpu/programbinarycache.h"
#include "gpu/texturepixels.h"

namespace
{
constexpr float field_of_view_degrees = 24.0f;
constexpr float steepest_view = 1.5f;  // radians: straight up or down has no sideways direction
constexpr float margin = 1.04f;
constexpr float cutaway_margin = 0.98f;        // closer: the block's near corner is in the middle of the picture
constexpr float cutaway_wall = 0.35f;          // steel around a hole, as a share of its width
constexpr float profile_height_mm = 3.0f;      // a 2D profile is a thin plate
constexpr float profile_tilt_degrees = 52.0f;  // that turns its outline to the camera
constexpr float lean_degrees = 38.0f;          // a long part leans, so it fills the square picture
const glm::vec3 view_direction{0.45f, -1.0f, 0.75f};
const glm::vec3 cutaway_view_direction{0.8f, -0.8f, 0.75f};  // straight into the corner that is cut away

/// \brief the turn from the scene to the camera's axes: right, up and towards the camera.
glm::mat3 viewTurn(const glm::vec3& direction)
{
   return glm::mat3(glm::lookAt(glm::normalize(direction), glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f)));
}

/// \brief the box around a box turned to the camera's axes.
Bounds inView(const Bounds& box, const glm::vec3& direction)
{
   const auto turn = viewTurn(direction);
   const auto centre = turn * (0.5f * (box.min + box.max));
   const auto reach = glm::mat3(glm::abs(turn[0]), glm::abs(turn[1]), glm::abs(turn[2])) * (0.5f * (box.max - box.min));
   return {centre - reach, centre + reach};
}

/// \brief shows a hole in a steel block whose front corner is cut away. The hole stays as it is, between the two.
/// \param hole the box around the hole; its surface is at z = 0
/// \return the box around the block
Bounds addCutaway(Scene& scene, const NodeLibrary& library, const Bounds& hole)
{
   const auto size = hole.max - hole.min;
   const float wall = cutaway_wall * std::min(size.x, size.y);
   const Bounds block{{hole.min.x - wall, hole.min.y - wall, hole.min.z - wall}, {hole.max.x + wall, hole.max.y + wall, 0.0f}};
   const auto add = [&](const Bounds& box, const char* operation, int index)
   {
      auto object = scene.makeShape(*library.find("box"), *library.find(operation));
      dressPart(object, library);
      const auto extent = box.max - box.min;
      object.shape.values[0].x = extent.y;  // a box's length runs along y
      object.shape.values[1].x = extent.x;
      object.shape.values[2].x = extent.z;
      object.transform.position = {0.5f * (box.min.x + box.max.x), 0.5f * (box.min.y + box.max.y), box.min.z};
      scene.insert(std::move(object), scene.root().id, index);
   };
   add(block, "union", 0);
   // from the hole's axis towards the camera
   add({{0.0f, block.min.y - 1.0f, block.min.z - 1.0f}, {block.max.x + 1.0f, 0.0f, hole.max.z + 1.0f}}, "subtract", 2);
   return block;
}

bool isLong(const Bounds& box)
{
   const auto size = box.max - box.min;
   return size.z > 1.3f * std::max(size.x, size.y);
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

std::string keyOf(const GeneratedScene& scene, bool cutter)
{
   Hash hash;
   hash.add(scene.code.data(), scene.code.size());
   hash.add(scene.parameters.data(), scene.parameters.size() * sizeof(float));
   for (const char* file : {"shaders/shading.glsl", "shaders/viewport.glsl"})
   {
      const auto text = embeddedText(file);
      hash.add(text.data(), text.size());
   }
   // the camera and the block around a hole follow from the shape and these
   const auto& view = cutter ? cutaway_view_direction : view_direction;
   for (const float value :
        {cutter ? cutaway_wall : 0.0f, field_of_view_degrees, cutter ? cutaway_margin : margin, lean_degrees, view.x, view.y, view.z})
   {
      hash.add(&value, sizeof(value));
   }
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

PartPreview::View PartPreview::frame(const Bounds& box, const glm::vec3& direction, float room)
{
   // a view from a side that just holds a box given along the camera's axes
   const auto size = box.max - box.min;
   const float half = 0.5f * room * std::max(size.x, size.y);
   return {
      glm::transpose(viewTurn(direction)) * (0.5f * (box.min + box.max)),
      glm::normalize(direction),
      half / std::tan(glm::radians(0.5f * field_of_view_degrees)) + 0.5f * size.z
   };
}

ViewportCamera PartPreview::camera(const View& view, const PreviewTurn& turn)
{
   auto toward = view.direction;
   if (turn != PreviewTurn())
   {
      const float azimuth = std::atan2(toward.y, toward.x) + turn.yaw;
      const float elevation = std::clamp(std::asin(toward.z) + turn.pitch, -steepest_view, steepest_view);
      toward = {std::cos(elevation) * std::cos(azimuth), std::cos(elevation) * std::sin(azimuth), std::sin(elevation)};
   }
   const float distance = view.distance / turn.zoom;
   ViewportCamera camera;
   camera.position = view.centre + distance * toward;
   camera.view = glm::lookAt(camera.position, view.centre, glm::vec3(0.0f, 0.0f, 1.0f));
   camera.projection = glm::perspective(glm::radians(field_of_view_degrees), 1.0f, 0.05f * distance, 10.0f * distance);
   return camera;
}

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
      _error.clear();
      _pending.clear();
      const auto* operation = library.find("union");
      if (operation == nullptr)
      {
         return 0;
      }
      _scene = Scene();
      auto object = (part.kind == NodeKind::Pattern) ? reliefSample(_scene, part, library) : _scene.makeShape(part, *operation);
      if (const auto* extrude = library.find("extrude"); (part.kind == NodeKind::Profile) && (extrude != nullptr))
      {
         auto& plate = object.modifiers.emplace_back(NodeInstance::fromType(*extrude));
         if (const int height = extrude->parameterIndex("height"); height >= 0)
         {
            plate.values[static_cast<std::size_t>(height)].x = profile_height_mm;
         }
      }
      const bool plain = part.tags.empty() && part.dress.material.empty();
      if (plain)
      {
         dressClay(object, library);
      }
      else if (part.kind != NodeKind::Pattern)
      {
         dressPart(object, library);
      }
      _object_id = object.id;
      _scene.insert(std::move(object), 0, 0);
      const auto code = generateSceneCode(_scene, library, ParameterBinding::Live);
      _pending_file = _folder.empty() ? _folder : (_folder / (part.id + "_" + keyOf(code, part.cutter) + ".rgba"));
      if (!_pending_file.empty())
      {
         if (const auto kept = readPicture(_pending_file); !kept.empty())
         {
            return keep(part.id, kept);
         }
      }
      if (!code.errors.empty())
      {
         _error = code.errors.front();
         return 0;
      }
      _pending = part.id;
      measure(library, Step::MeasureUpright);
   }
   if (_step != Step::Draw)
   {
      if (!_measurement->step(_programs, false))
      {
         return std::nullopt;
      }
      const auto box = _measurement->result();
      if (!box)
      {
         _pending.clear();
         _error = _measurement->error();
         return 0;
      }
      auto& object = *_scene.find(_object_id);
      auto& transform = object.transform;
      if (part.cutter)
      {
         object.operation = NodeInstance::fromType(*library.find("subtract"));
         _view = frame(inView(addCutaway(_scene, library, *box), cutaway_view_direction), cutaway_view_direction, cutaway_margin);
      }
      else if (_step == Step::MeasureUpright)
      {
         const bool profile = part.kind == NodeKind::Profile;
         _lean = {profile ? profile_tilt_degrees : 0.0f, (!profile && isLong(*box)) ? lean_degrees : 0.0f, 0.0f};
         transform.rotation_degrees = _lean;
         transform = Transform::fromMatrix(glm::mat4(viewTurn(view_direction)) * transform.toParent());
         measure(library, Step::MeasureInView);
         return std::nullopt;
      }
      else
      {
         transform = Transform();
         transform.rotation_degrees = _lean;
         _view = frame(*box, view_direction, margin);
      }
      _step = Step::Draw;
      if (!_renderer.requestScene(generateSceneCode(_scene, library, ParameterBinding::Live), true))
      {
         _pending.clear();
         _error = _renderer.compileError();
         return 0;
      }
   }
   const auto result = _renderer.pollScene();
   if (_renderer.sceneBuildProgress().building)
   {
      return std::nullopt;
   }
   _pending.clear();
   if (result && !*result)
   {
      _error = _renderer.compileError();
      return 0;
   }
   _drawn_view = _view;
   ViewportSettings settings;
   settings.show_grid = false;
   _renderer.render(pixels, pixels, camera(_view, {}), settings);
   ++_drawn;
   const auto rgba = readTextureRgba(_renderer.colorTexture(), pixels, pixels);
   if (!_pending_file.empty())
   {
      writePicture(_pending_file, rgba);
      removeOlder(_pending_file, part.id);
   }
   return keep(part.id, rgba);
}

unsigned int PartPreview::turn(const std::string& part_id, const PreviewTurn& turn)
{
   if (!_drawn_view)
   {
      return 0;
   }
   ViewportSettings settings;
   settings.show_grid = false;
   _renderer.render(pixels, pixels, camera(*_drawn_view, turn), settings);
   return keep(part_id, readTextureRgba(_renderer.colorTexture(), pixels, pixels));
}

const std::string& PartPreview::error() const
{
   return _error;
}

void PartPreview::measure(const NodeLibrary& library, Step step)
{
   auto buffers = _measurement ? _measurement->takeBuffers() : CellBuffers();
   _measurement.emplace(generateObjectCode(_scene, library, _object_id), std::move(buffers));
   _step = step;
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
      // a tile wider than the picture goes on with the background at its edge
      glTextureParameteri(texture, GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_CLAMP_TO_EDGE));
      glTextureParameteri(texture, GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_CLAMP_TO_EDGE));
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
   _programs.clear();
   _pending.clear();
}
