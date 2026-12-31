#include "gpu/surfacesampler.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <glm/vec4.hpp>

#include "core/embeddedfiles.h"
#include "core/workpieces.h"
#include "gpu/gl.h"
#include "gpu/glportable.h"
#include "gpu/glversion.h"
#include "gpu/imagetextures.h"
#include "gpu/shaderprogram.h"
#include "gpu/volumetextures.h"

namespace
{
constexpr auto compute_header = "#version 450\n#line 1 1\n";
constexpr auto bake_main_line = "\n#line 1 2\n";
// makes shaders/surfacebake.glsl write the surface coordinates of surface check code instead of the material
constexpr auto coordinates_define = "#define BAKE_SURFACE_COORDINATES\n";
constexpr GLuint scene_parameter_binding = 0;
constexpr GLuint point_binding = 1;
constexpr GLuint sample_binding = 2;
constexpr int group_size = 64;  // matches local_size in shaders/surfacebake.glsl
// points per dispatch: occlusion costs about 60 map() calls per point, so dispatches stay short for the driver's timeout
constexpr std::size_t max_points_per_dispatch = std::size_t{32} * 1024;
constexpr std::size_t first_points_per_dispatch = 1024;
constexpr int projection_steps = 4;
constexpr float normal_step_mm = 0.01f;
// loop ends of shaders/surfacebake.glsl
constexpr int gradient_samples = 5;
constexpr int occlusion_samples = 60;
constexpr int curvature_samples = 7;
}  // namespace

struct SurfaceSampler::Impl
{
   ShaderProgram program;
   std::string code;          //!< the scene code the program was built from
   bool coordinates = false;  //!< built to write surface coordinates (BAKE_SURFACE_COORDINATES)
   GLuint parameter_buffer = 0;
   GLuint point_buffer = 0;
   GLuint sample_buffer = 0;
   ImageTextures images;  //!< the decal and image layer pictures the scene code samples
};

SurfaceSampler::SurfaceSampler() : _impl(new Impl)
{
}

SurfaceSampler::~SurfaceSampler()
{
   if (_impl->parameter_buffer != 0)
   {
      const GLuint buffers[] = {_impl->parameter_buffer, _impl->point_buffer, _impl->sample_buffer};
      glDeleteBuffers(3, buffers);
   }
   delete _impl;
}

bool SurfaceSampler::sample(
   const GeneratedScene& scene,
   const std::vector<glm::vec3>& points,
   const std::vector<glm::vec3>& normals,
   float occlusion_distance,
   float curvature_step,
   std::vector<SurfaceSample>& samples,
   std::string& error
)
{
   std::vector<glm::vec4> output;
   if (!run(scene, false, points, normals, occlusion_distance, curvature_step, output, error))
   {
      return false;
   }
   samples.assign(points.size(), SurfaceSample{});
   for (std::size_t i = 0; i < points.size(); ++i)
   {
      auto& sample = samples[i];
      sample.normal = glm::vec3(output[3 * i]);
      sample.occlusion = output[3 * i].w;
      sample.color = glm::vec3(output[3 * i + 1]);
      sample.roughness = output[3 * i + 1].w;
      sample.metallic = output[3 * i + 2].x;
      sample.curvature = output[3 * i + 2].y;
   }
   return true;
}

bool SurfaceSampler::sampleCoordinates(
   const GeneratedScene& scene,
   const std::vector<glm::vec3>& points,
   const std::vector<glm::vec3>& normals,
   float occlusion_distance,
   std::vector<SurfaceCoordinateSample>& samples,
   std::string& error
)
{
   std::vector<glm::vec4> output;
   if (!run(scene, true, points, normals, occlusion_distance, normal_step_mm, output, error))
   {
      return false;
   }
   samples.assign(points.size(), SurfaceCoordinateSample{});
   for (std::size_t i = 0; i < points.size(); ++i)
   {
      // the surface check code packs the coordinates into the look (SceneCodeBuilder::surfaceCheckStatements)
      auto& sample = samples[i];
      const auto& coordinates = output[3 * i + 1];
      const auto& lengths = output[3 * i + 2];
      sample.normal = glm::vec3(output[3 * i]);
      sample.occlusion = output[3 * i].w;
      sample.object_id = static_cast<int>(std::lround(coordinates.w));
      sample.part = static_cast<int>(std::lround(coordinates.z)) - 1;
      sample.around = coordinates.x;
      sample.along = coordinates.y;
      sample.ring = lengths.x;
      sample.part_length = lengths.y;
   }
   return true;
}

bool SurfaceSampler::run(
   const GeneratedScene& scene,
   bool coordinates,
   const std::vector<glm::vec3>& points,
   const std::vector<glm::vec3>& normals,
   float occlusion_distance,
   float curvature_step,
   std::vector<glm::vec4>& output,
   std::string& error
)
{
   output.assign(points.size() * 3, glm::vec4(0.0f));
   if (points.empty())
   {
      return true;
   }
   if (_impl->parameter_buffer == 0)
   {
      glCreateBuffers(1, &_impl->parameter_buffer);
      glCreateBuffers(1, &_impl->point_buffer);
      glCreateBuffers(1, &_impl->sample_buffer);
   }
   if (!_impl->program.isValid() || (_impl->code != scene.code) || (_impl->coordinates != coordinates))
   {
      _impl->program = ShaderProgram();
      const auto bake_main = embeddedText("shaders/surfacebake.glsl");
      // on OpenGL 4.1 the program writes these instead (see ProgramBuild::startCompute)
      if (!_impl->program.buildCompute(
             {compute_header, coordinates ? coordinates_define : "", scene.code, bake_main_line, bake_main},
             error,
             {"bake_normal", "bake_color", "bake_metallic"}
          ))
      {
         return false;
      }
      _impl->code = scene.code;
      _impl->coordinates = coordinates;
   }
   VolumeTextures::shared().bind(scene);
   _impl->images.upload(scene.images);
   _impl->images.bind();
   static const float unused_parameter = 0.0f;
   const auto* parameters = scene.parameters.empty() ? &unused_parameter : scene.parameters.data();
   const auto parameter_count = std::max<std::size_t>(scene.parameters.size(), 1);
   glNamedBufferData(_impl->parameter_buffer, static_cast<GLsizeiptr>(parameter_count * sizeof(float)), parameters, GL_DYNAMIC_DRAW);

   const auto id = _impl->program.id();
   glProgramUniform1i(id, _impl->program.uniformLocation("u_steps"), projection_steps);
   glProgramUniform1i(id, _impl->program.uniformLocation("u_gradient_samples"), gradient_samples);
   glProgramUniform1i(
      id, _impl->program.uniformLocation("u_around_samples"), coordinates ? occlusion_samples : occlusion_samples + curvature_samples
   );
   glProgramUniform1f(id, _impl->program.uniformLocation("u_normal_step"), normal_step_mm);
   glProgramUniform1f(id, _impl->program.uniformLocation("u_ao_distance"), occlusion_distance);
   glProgramUniform1f(id, _impl->program.uniformLocation("u_curvature_step"), curvature_step);
   const auto count_location = _impl->program.uniformLocation("u_count");

   const auto chunk = std::min(points.size(), max_points_per_dispatch);
   glNamedBufferData(_impl->point_buffer, static_cast<GLsizeiptr>(chunk * 2 * sizeof(glm::vec4)), nullptr, GL_DYNAMIC_DRAW);
   glNamedBufferData(_impl->sample_buffer, static_cast<GLsizeiptr>(chunk * 3 * sizeof(glm::vec4)), nullptr, GL_DYNAMIC_READ);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, scene_parameter_binding, _impl->parameter_buffer);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, point_binding, _impl->point_buffer);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, sample_binding, _impl->sample_buffer);

   std::vector<glm::vec4> input(chunk * 2);
   WorkPieces pieces({.least = group_size, .first = first_points_per_dispatch, .most = chunk, .growth = 4});
   for (std::size_t first = 0, count = 0; first < points.size(); first += count)
   {
      count = std::min(pieces.size(), points.size() - first);
      const auto started = std::chrono::steady_clock::now();
      for (std::size_t i = 0; i < count; ++i)
      {
         input[2 * i] = glm::vec4(points[first + i], 0.0f);
         input[2 * i + 1] = glm::vec4(normals[first + i], 0.0f);
      }
      glNamedBufferSubData(_impl->point_buffer, 0, static_cast<GLsizeiptr>(count * 2 * sizeof(glm::vec4)), input.data());
      glProgramUniform1i(id, count_location, static_cast<GLint>(count));
      if (glversion::isPortable())
      {
         glportable::capturePoints(
            id, _impl->sample_buffer, 0, static_cast<GLsizeiptr>(count * 3 * sizeof(glm::vec4)), static_cast<int>(count)
         );
      }
      else
      {
         glUseProgram(id);
         glDispatchCompute(static_cast<GLuint>((count + group_size - 1) / group_size), 1, 1);
         glUseProgram(0);
         glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
      }
      glGetNamedBufferSubData(_impl->sample_buffer, 0, static_cast<GLsizeiptr>(count * 3 * sizeof(glm::vec4)), output.data() + 3 * first);
      pieces.finished(count, started);
   }
   return true;
}
