#include "gpu/materialpreview.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

#include "core/scene.h"
#include "core/shadergenerator.h"
#include "gpu/gl.h"

namespace
{
// The sphere primitive's default radius is 10 mm; the camera sees it from above the front, like a material ball.
constexpr float camera_distance_mm = 48.0f;
constexpr float field_of_view_degrees = 30.0f;
constexpr float steepest_view = 1.5f;  // radians: straight up or down has no sideways direction
constexpr float near_plane_mm = 1.0f;
constexpr float far_plane_mm = 500.0f;
const glm::vec3 view_direction{0.45f, -1.0f, 0.55f};

Scene makeBallScene(const NodeLibrary& library, const std::vector<MaterialLayer>& layers)
{
   Scene scene;
   const NodeType* sphere = library.find("sphere");
   const NodeType* operation = library.find("union");
   if ((sphere == nullptr) || (operation == nullptr))
   {
      return scene;
   }
   SceneObject ball = scene.makeShape(*sphere, *operation);
   ball.material = layers;
   scene.insert(std::move(ball), 0, 0);
   return scene;
}

Scene makeBallScene(const NodeLibrary& library, const NodeType& material)
{
   MaterialLayer base;
   base.setLook(material, library);
   return makeBallScene(library, {base});
}

ViewportCamera makeBallCamera(float yaw = 0, float pitch = 0, float zoom = 1)
{
   ViewportCamera camera;
   const auto direction = glm::normalize(view_direction);
   const float azimuth = std::atan2(direction.y, direction.x) + yaw;
   const float elevation = std::clamp(std::asin(direction.z) + pitch, -steepest_view, steepest_view);
   camera.position = (camera_distance_mm / zoom) *
                     glm::vec3(std::cos(elevation) * std::cos(azimuth), std::cos(elevation) * std::sin(azimuth), std::sin(elevation));
   camera.view = glm::lookAt(camera.position, glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
   camera.projection = glm::perspective(glm::radians(field_of_view_degrees), 1.0f, near_plane_mm, far_plane_mm);
   return camera;
}
}  // namespace

MaterialPreview::~MaterialPreview()
{
   clear();
}

bool MaterialPreview::initialize(std::string& error)
{
   _ready = _renderer.initialize(error, true, ViewportRenderer::Output::MaterialBall);
   return _ready;
}

unsigned int MaterialPreview::render(const NodeLibrary& library, const std::string& material_id, int size)
{
   const NodeType* material = library.find(material_id);
   if (!_ready || (material == nullptr) ||
       !_renderer.setScene(generateSceneCode(makeBallScene(library, *material), library, ParameterBinding::Live)))
   {
      return 0;
   }
   return drawBall(material_id, size, makeBallCamera());
}

std::optional<unsigned int> MaterialPreview::pollPreview(const NodeLibrary& library, const std::string& material_id, int size)
{
   if (!_ready)
   {
      return 0;
   }
   if (_pending != material_id)
   {
      _error.clear();
      const auto* material = library.find(material_id);
      if (!material || !_renderer.requestScene(generateSceneCode(makeBallScene(library, *material), library, ParameterBinding::Live), true))
      {
         _error = _renderer.compileError();
         return 0;
      }
      _pending = material_id;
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
   return drawBall(material_id, size, makeBallCamera());
}

unsigned int MaterialPreview::drawBall(const std::string& material_id, int size, const ViewportCamera& camera)
{
   ViewportSettings settings;
   settings.show_grid = false;
   _renderer.render(size, size, camera, settings);

   GLuint& texture = _textures[material_id];
   if (texture == 0)
   {
      glCreateTextures(GL_TEXTURE_2D, 1, &texture);
      glTextureStorage2D(texture, 1, GL_RGBA8, size, size);
      glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
      glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
   }
   glCopyImageSubData(_renderer.colorTexture(), GL_TEXTURE_2D, 0, 0, 0, 0, texture, GL_TEXTURE_2D, 0, 0, 0, 0, size, size, 1);
   return texture;
}

unsigned int MaterialPreview::turn(const std::string& material_id, int size, float yaw, float pitch, float zoom)
{
   return texture(material_id) == 0 ? 0 : drawBall(material_id, size, makeBallCamera(yaw, pitch, zoom));
}

const std::string& MaterialPreview::error() const
{
   return _error;
}

unsigned int MaterialPreview::texture(const std::string& material_id) const
{
   const auto it = _textures.find(material_id);
   return (it != _textures.end()) ? it->second : 0;
}

void MaterialPreview::clear()
{
   for (const auto& [id, texture] : _textures)
   {
      glDeleteTextures(1, &texture);
   }
   _pending.clear();
   _textures.clear();
}

bool LayerPreview::request(const NodeLibrary& library, const std::vector<MaterialLayer>& layers, std::string& error)
{
   if (!_ready)
   {
      _ready = _renderer.initialize(error, true, ViewportRenderer::Output::MaterialBall);
      if (!_ready)
      {
         return false;
      }
   }
   const auto scene = generateSceneCode(makeBallScene(library, layers), library, ParameterBinding::Live);
   if (!scene.errors.empty())
   {
      error = scene.errors.front();
      return false;
   }
   return _renderer.requestScene(scene, true);
}

std::optional<unsigned int> LayerPreview::poll(float yaw, float pitch)
{
   const auto result = _renderer.pollScene();
   if (result && !*result)
   {
      return 0;
   }
   if (_renderer.sceneBuildProgress().building)
   {
      return std::nullopt;
   }
   ViewportSettings settings;
   settings.show_grid = false;
   _renderer.render(320, 320, makeBallCamera(yaw, pitch), settings);
   return _renderer.colorTexture();
}
