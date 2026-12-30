#include "gpu/raycaster.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <glm/vec4.hpp>

#include "core/embeddedfiles.h"
#include "core/workpieces.h"
#include "gpu/gl.h"
#include "gpu/glportable.h"
#include "gpu/glversion.h"
#include "gpu/shaderprogram.h"
#include "gpu/volumetextures.h"

namespace
{
constexpr auto compute_header = "#version 450\n#line 1 1\n";
constexpr auto main_line = "\n#line 1 2\n";
constexpr GLuint parameter_binding = 0;
constexpr GLuint ray_binding = 1;
constexpr GLuint hit_binding = 2;
constexpr int group_size = 64;  // matches local_size in shaders/raycast.glsl
constexpr std::size_t max_rays_per_dispatch = 4096;
constexpr std::size_t first_rays_per_dispatch = 256;
constexpr int max_steps = 400;
constexpr float precision_mm = 1e-3f;
constexpr float reach_mm = 1e6f;
}  // namespace

struct RayCaster::Impl
{
   ShaderProgram program;
   std::string code;  //!< the scene code the program was built from
   std::array<GLuint, 3> buffers{};
};

RayCaster::RayCaster() : _impl(new Impl)
{
}

RayCaster::~RayCaster()
{
   if (_impl->buffers[0] != 0)
   {
      glDeleteBuffers(static_cast<GLsizei>(_impl->buffers.size()), _impl->buffers.data());
   }
   delete _impl;
}

bool RayCaster::cast(
   const GeneratedScene& scene,
   const std::vector<Ray>& rays,
   std::vector<std::optional<float>>& distances,
   std::string& error
)
{
   distances.assign(rays.size(), std::nullopt);
   if (rays.empty())
   {
      return true;
   }
   auto& [parameters, points, hits] = _impl->buffers;
   if (parameters == 0)
   {
      for (GLuint& buffer : _impl->buffers)
      {
         glCreateBuffers(1, &buffer);
      }
   }
   if (!_impl->program.isValid() || (_impl->code != scene.code))
   {
      _impl->program = ShaderProgram();
      if (!_impl->program.buildCompute({compute_header, scene.code, main_line, embeddedText("shaders/raycast.glsl")}, error, {"ray_hit"}))
      {
         return false;
      }
      _impl->code = scene.code;
   }
   VolumeTextures::shared().bind(scene);
   const std::vector<float> values = scene.parameters.empty() ? std::vector<float>{0.0f} : scene.parameters;
   glNamedBufferData(parameters, static_cast<GLsizeiptr>(values.size() * sizeof(float)), values.data(), GL_DYNAMIC_DRAW);
   const auto id = _impl->program.id();
   glProgramUniform1i(id, _impl->program.uniformLocation("u_steps"), max_steps);
   glProgramUniform1f(id, _impl->program.uniformLocation("u_precision"), precision_mm);

   const auto chunk = std::min(rays.size(), max_rays_per_dispatch);
   glNamedBufferData(points, static_cast<GLsizeiptr>(chunk * 2 * sizeof(glm::vec4)), nullptr, GL_DYNAMIC_DRAW);
   glNamedBufferData(hits, static_cast<GLsizeiptr>(chunk * sizeof(glm::vec4)), nullptr, GL_DYNAMIC_READ);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, parameter_binding, parameters);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, ray_binding, points);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, hit_binding, hits);

   std::vector<glm::vec4> input(chunk * 2);
   std::vector<glm::vec4> output(chunk);
   WorkPieces pieces({.least = group_size, .first = first_rays_per_dispatch, .most = chunk, .growth = 4});
   for (std::size_t first = 0, count = 0; first < rays.size(); first += count)
   {
      count = std::min(pieces.size(), rays.size() - first);
      const auto started = std::chrono::steady_clock::now();
      const auto hit_size = static_cast<GLsizeiptr>(count * sizeof(glm::vec4));
      for (std::size_t i = 0; i < count; ++i)
      {
         input[2 * i] = glm::vec4(rays[first + i].origin, reach_mm);
         input[2 * i + 1] = glm::vec4(rays[first + i].direction, 0.0f);
      }
      glNamedBufferSubData(points, 0, 2 * hit_size, input.data());
      glProgramUniform1i(id, _impl->program.uniformLocation("u_count"), static_cast<GLint>(count));
      if (glversion::isPortable())
      {
         glportable::capturePoints(id, hits, 0, hit_size, static_cast<int>(count));
      }
      else
      {
         glUseProgram(id);
         glDispatchCompute(static_cast<GLuint>((count + group_size - 1) / group_size), 1, 1);
         glUseProgram(0);
         glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
      }
      glGetNamedBufferSubData(hits, 0, hit_size, output.data());
      pieces.finished(count, started);
      for (std::size_t i = 0; i < count; ++i)
      {
         if (output[i].y > 0.5f)
         {
            distances[first + i] = output[i].x;
         }
      }
   }
   return true;
}
