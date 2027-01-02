#include "gpu/partpreview.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <utility>

#include "core/shadergenerator.h"

namespace
{
constexpr float field_of_view_degrees = 24.0f;
constexpr float steepest_view = 1.5f;  // radians: straight up or down has no sideways direction
constexpr float margin = 1.04f;
constexpr float cutaway_margin = 0.98f;        // closer: the block's near corner is in the middle of the picture
constexpr float cutaway_wall = 0.35f;          // the block around a hole, as a share of its width
constexpr float profile_tilt_degrees = 52.0f;  // turns a 2D profile, a thin plate, to the camera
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

/// \brief shows a hole in a pale block whose front corner is cut away. The hole stays as it is, between the two.
/// \param hole the box around the hole; its surface is at z = 0
/// \return the box around the block
Bounds addCutaway(TileSubject& subject, const NodeLibrary& library, const Bounds& hole)
{
   auto& scene = subject.scene;
   const auto size = hole.max - hole.min;
   const float wall = cutaway_wall * std::min(size.x, size.y);
   const Bounds block{{hole.min.x - wall, hole.min.y - wall, hole.min.z - wall}, {hole.max.x + wall, hole.max.y + wall, 0.0f}};
   const auto add = [&](const Bounds& box, const char* operation, int index)
   {
      auto object = scene.makeShape(*library.find("box"), *library.find(operation));
      const auto extent = box.max - box.min;
      object.shape.values[0].x = extent.y;  // a box's length runs along y
      object.shape.values[1].x = extent.x;
      object.shape.values[2].x = extent.z;
      object.transform.position = {0.5f * (box.min.x + box.max.x), 0.5f * (box.min.y + box.max.y), box.min.z};
      subject.parts[scene.insert(std::move(object), scene.root().id, index)] = iconpicture::Part::Light;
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

/// \brief gives a shape without an end, such as a half space, one: what is left of it in a block.
void cutToBlock(TileSubject& subject, const NodeLibrary& library)
{
   constexpr glm::vec3 size{24.0f, 24.0f, 12.0f};
   auto& scene = subject.scene;
   auto group = scene.makeGroup("Cut", *library.find("union"));
   group.children.push_back(*scene.find(subject.object_id));
   auto block = scene.makeShape(*library.find("box"), *library.find("intersect"));
   block.shape.values[0].x = size.y;
   block.shape.values[1].x = size.x;
   block.shape.values[2].x = size.z;
   block.transform.position.z = -0.5f * size.z;
   group.children.push_back(std::move(block));
   scene.remove(subject.object_id);
   subject.object_id = scene.insert(std::move(group), scene.root().id, 0);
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
   if (view.half_above > 0.0f)
   {
      camera.orthographic = true;
      camera.position = view.centre + glm::vec3(0.0f, 0.0f, distance);
      camera.view = glm::lookAt(camera.position, view.centre, glm::vec3(0.0f, 1.0f, 0.0f));
      camera.projection = glm::ortho(-view.half_above, view.half_above, -view.half_above, view.half_above, 0.0f, 2.0f * distance);
      return camera;
   }
   camera.position = view.centre + distance * toward;
   camera.view = glm::lookAt(camera.position, view.centre, glm::vec3(0.0f, 0.0f, 1.0f));
   camera.projection = glm::perspective(glm::radians(field_of_view_degrees), 1.0f, 0.05f * distance, 10.0f * distance);
   return camera;
}

bool PartPreview::initialize(std::string& error)
{
   _ready = _renderer.initialize(error, true, ViewportRenderer::Output::MaterialBall);
   return _ready;
}

void PartPreview::start(TileSubject subject, const NodeLibrary& library)
{
   _subject = std::move(subject);
   _cut = false;
   _error.clear();
   measure(library, Step::MeasureUpright);
}

std::optional<bool> PartPreview::poll(const NodeLibrary& library)
{
   if (!_ready)
   {
      return false;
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
         _error = _measurement->error();
         if (!_error.empty() || _cut || _subject.cutter)
         {
            return false;
         }
         _cut = true;
         cutToBlock(_subject, library);
         measure(library, Step::MeasureUpright);
         return std::nullopt;
      }
      auto& object = *_subject.scene.find(_subject.object_id);
      auto& transform = object.transform;
      if (_subject.cutter)
      {
         object.operation = NodeInstance::fromType(*library.find("subtract"));
         _view = frame(inView(addCutaway(_subject, library, *box), cutaway_view_direction), cutaway_view_direction, cutaway_margin);
      }
      else if (_subject.from_above)
      {
         const auto size = box->max - box->min;
         _view = {0.5f * (box->min + box->max), {0.0f, 0.0f, 1.0f}, size.z + 10.0f, 0.5f * margin * std::max(size.x, size.y)};
      }
      else if (_step == Step::MeasureUpright)
      {
         const bool profile = _subject.kind == NodeKind::Profile;
         _lean = {profile ? profile_tilt_degrees : 0.0f, (!profile && !_subject.upright && isLong(*box)) ? lean_degrees : 0.0f, 0.0f};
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
      auto code = generateSceneCode(_subject.scene, library, ParameterBinding::Live);
      // only what the rays meet first counts, and such a program is built much faster
      code.code.insert(0, "#define FIRST_HIT_SHADING\n");
      if (!_renderer.requestScene(code, true))
      {
         _error = _renderer.compileError();
         return false;
      }
   }
   const auto result = _renderer.pollScene();
   if (_renderer.sceneBuildProgress().building)
   {
      return std::nullopt;
   }
   if (result && !*result)
   {
      _error = _renderer.compileError();
      return false;
   }
   _drawn = true;
   draw({});
   return true;
}

void PartPreview::draw(const PreviewTurn& turn)
{
   if (!_drawn)
   {
      return;
   }
   ViewportSettings settings;
   settings.show_grid = false;
   settings.draft = true;
   _renderer.render(pixels, pixels, camera(_view, turn), settings);
   const auto seen = _renderer.seenSurfaces();
   _picture = {pixels, std::vector<iconpicture::Hit>(seen.size())};
   std::ranges::transform(
      seen,
      _picture.hits.begin(),
      [this](const SeenSurface& surface) -> iconpicture::Hit
      {
         if (surface.object_id < 0)
         {
            return {};
         }
         const auto part = _subject.parts.find(surface.object_id);
         return {(part != _subject.parts.end()) ? part->second : iconpicture::Part::Colour, iconpicture::toneOf(surface.normal)};
      }
   );
}

const iconpicture::Picture& PartPreview::picture() const
{
   return _picture;
}

const std::string& PartPreview::error() const
{
   return _error;
}

void PartPreview::measure(const NodeLibrary& library, Step step)
{
   auto buffers = _measurement ? _measurement->takeBuffers() : CellBuffers();
   _measurement.emplace(generateObjectCode(_subject.scene, library, _subject.object_id), std::move(buffers));
   _step = step;
}
