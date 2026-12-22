#ifndef GPU_CHECKS_CHECKCOMMON_H
#define GPU_CHECKS_CHECKCOMMON_H

#include <filesystem>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "core/nodelibrary.h"
#include "core/scene.h"
#include "gpu/viewportrenderer.h"

/// \brief shared parts of the GPU checks: the test scene, the image helpers and the context a check runs with.
namespace gpucheck
{
constexpr int image_width = 512;
constexpr int image_height = 384;
constexpr int rgba_channels = 4;
constexpr float field_of_view_degrees = 35.0f;
constexpr float near_plane_mm = 1.0f;
constexpr float far_plane_mm = 5000.0f;
constexpr float twist_angle_degrees = 60.0f;
constexpr float twist_height_mm = 40.0f;
constexpr glm::vec3 sphere_center{22.0f, -22.0f, 26.0f};

/// \brief a twisted group: a rounded box with a smooth-subtracted cylinder hole, plus a sphere
struct TestScene
{
   Scene scene;
   int box_id = 0;
   int cylinder_id = 0;
   int sphere_id = 0;
   int group_id = 0;
};

/// \brief what every check gets: the shared test scene, the node library and the folder for written images.
struct CheckContext
{
   const TestScene& test;
   const NodeLibrary& library;
   const std::filesystem::path& folder;
};

// writes bottom-up RGBA pixels (as OpenGL returns them) to a 24-bit BMP, which is stored bottom-up too
bool writeBmp(const std::filesystem::path& path, int width, int height, const std::vector<unsigned char>& rgba);
std::vector<unsigned char> readTexture(unsigned int texture, int width, int height);
const NodeType& requireType(const NodeLibrary& library, const char* id);
void setValue(NodeInstance& instance, const NodeType& type, const char* name, const glm::vec3& value);
TestScene buildScene(const NodeLibrary& library);
ViewportCamera makeCamera();

// returns the viewport pixel (origin top left) a world point projects to
glm::ivec2 projectToPixel(const ViewportCamera& camera, const glm::vec3& world);
}  // namespace gpucheck

#endif  // GPU_CHECKS_CHECKCOMMON_H
