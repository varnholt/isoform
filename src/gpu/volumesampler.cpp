#include "gpu/volumesampler.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>

#include "core/embeddedfiles.h"
#include "gpu/gl.h"
#include "gpu/shaderprogram.h"

namespace
{
constexpr auto compute_header = "#version 450\n#line 1 1\n";
constexpr auto sampler_main_line = "\n#line 1 2\n";

constexpr GLuint scene_parameter_binding = 0;
constexpr GLuint distance_binding = 1;
constexpr int work_group_size = 8;  // matches local_size in shaders/volumesample.glsl

// one slab holds at most this many samples (32 MiB of floats), so even a 512^3 grid needs little GPU memory
// and no single dispatch runs long enough to trip the driver's timeout
constexpr std::size_t max_slab_samples = std::size_t{8} * 1024 * 1024;

// findBounds samples about this many points along the longest side of the box, twice
constexpr int bounds_samples_per_side = 64;

// half the diagonal of a unit cube: every surface point lies within this many cells of a sample
const float half_cell_diagonal = 0.5f * std::sqrt(3.0f);

struct SamplerUniforms
{
   GLint origin = -1;
   GLint cell_size = -1;
   GLint slab_size = -1;
   GLint slab_z = -1;
};

GLuint groupCount(int samples)
{
   return static_cast<GLuint>((samples + work_group_size - 1) / work_group_size);
}

// samples the box on a grid and returns the box around every sample that may touch the surface, padded by one cell
std::optional<Bounds> searchSurface(VolumeSampler& sampler, const GeneratedScene& scene, const Bounds& box, std::string& error)
{
   const auto extent = box.max - box.min;
   const auto longest_side = std::max({extent.x, extent.y, extent.z});
   if (longest_side <= 0.0f)
   {
      return std::nullopt;
   }

   DistanceGrid grid;
   grid.origin = box.min;
   grid.cell_size = longest_side / static_cast<float>(bounds_samples_per_side - 1);
   grid.size = glm::ivec3(glm::ceil(extent / grid.cell_size)) + 1;
   if (!sampler.sample(scene, grid, error))
   {
      return std::nullopt;
   }

   // every surface point is within half a cell diagonal of some sample, so such a sample reads at most that distance
   const auto threshold = half_cell_diagonal * grid.cell_size;
   std::optional<Bounds> found;
   for (int z = 0; z < grid.size.z; z++)
   {
      for (int y = 0; y < grid.size.y; y++)
      {
         for (int x = 0; x < grid.size.x; x++)
         {
            if (grid.at(x, y, z) > threshold)
            {
               continue;
            }
            const auto position = grid.origin + glm::vec3(x, y, z) * grid.cell_size;
            if (!found)
            {
               found = Bounds{position, position};
            }
            found->min = glm::min(found->min, position);
            found->max = glm::max(found->max, position);
         }
      }
   }

   if (found)
   {
      // the surface can reach up to half a cell past the outermost marked sample; one cell is safely enough
      found->min -= glm::vec3(grid.cell_size);
      found->max += glm::vec3(grid.cell_size);
   }
   return found;
}
}  // namespace

struct VolumeSampler::Impl
{
   ShaderProgram program;
   SamplerUniforms uniforms;
   std::string scene_code;  //!< code of the program in use
   GLuint parameter_buffer = 0;
   GLuint distance_buffer = 0;
   std::size_t distance_capacity = 0;  //!< floats the distance buffer holds

   bool prepare(const GeneratedScene& scene, std::string& error);
};

bool VolumeSampler::Impl::prepare(const GeneratedScene& scene, std::string& error)
{
   if (!program.isValid() || (scene.code != scene_code))
   {
      const auto sampler_main = embeddedText("shaders/volumesample.glsl");
      ShaderProgram built;
      if (!built.buildCompute({compute_header, scene.code, sampler_main_line, sampler_main}, error))
      {
         return false;
      }
      program = std::move(built);
      uniforms.origin = program.uniformLocation("u_origin");
      uniforms.cell_size = program.uniformLocation("u_cell_size");
      uniforms.slab_size = program.uniformLocation("u_slab_size");
      uniforms.slab_z = program.uniformLocation("u_slab_z");
      scene_code = scene.code;
   }

   // an empty buffer cannot be bound, so a scene without parameters still gets one float
   static const float unused_parameter = 0.0f;
   const auto* data = scene.parameters.empty() ? &unused_parameter : scene.parameters.data();
   const auto count = std::max<std::size_t>(scene.parameters.size(), 1);
   glNamedBufferData(parameter_buffer, static_cast<GLsizeiptr>(count * sizeof(float)), data, GL_DYNAMIC_DRAW);
   return true;
}

VolumeSampler::VolumeSampler() : _impl(new Impl)
{
}

VolumeSampler::~VolumeSampler()
{
   if (_impl->parameter_buffer != 0)
   {
      glDeleteBuffers(1, &_impl->parameter_buffer);
   }
   if (_impl->distance_buffer != 0)
   {
      glDeleteBuffers(1, &_impl->distance_buffer);
   }
   delete _impl;
}

bool VolumeSampler::initialize(std::string& error)
{
   if (!loadGlFunctions(error))
   {
      error = "OpenGL functions missing: " + error;
      return false;
   }
   glCreateBuffers(1, &_impl->parameter_buffer);
   glCreateBuffers(1, &_impl->distance_buffer);
   return true;
}

bool VolumeSampler::sample(const GeneratedScene& scene, DistanceGrid& grid, std::string& error)
{
   if ((grid.size.x <= 0) || (grid.size.y <= 0) || (grid.size.z <= 0))
   {
      error = "the grid has no samples";
      return false;
   }
   if (!_impl->prepare(scene, error))
   {
      return false;
   }

   const auto layer_samples = static_cast<std::size_t>(grid.size.x) * static_cast<std::size_t>(grid.size.y);
   const auto slab_layers = static_cast<int>(std::clamp<std::size_t>(max_slab_samples / layer_samples, 1, grid.size.z));
   const auto slab_capacity = layer_samples * static_cast<std::size_t>(slab_layers);
   if (slab_capacity > _impl->distance_capacity)
   {
      glNamedBufferData(_impl->distance_buffer, static_cast<GLsizeiptr>(slab_capacity * sizeof(float)), nullptr, GL_DYNAMIC_READ);
      _impl->distance_capacity = slab_capacity;
   }

   grid.values.resize(layer_samples * static_cast<std::size_t>(grid.size.z));

   const auto program = _impl->program.id();
   glProgramUniform3f(program, _impl->uniforms.origin, grid.origin.x, grid.origin.y, grid.origin.z);
   glProgramUniform1f(program, _impl->uniforms.cell_size, grid.cell_size);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, scene_parameter_binding, _impl->parameter_buffer);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, distance_binding, _impl->distance_buffer);
   glUseProgram(program);

   for (int slab_z = 0; slab_z < grid.size.z; slab_z += slab_layers)
   {
      const auto layers = std::min(slab_layers, grid.size.z - slab_z);
      glProgramUniform3i(program, _impl->uniforms.slab_size, grid.size.x, grid.size.y, layers);
      glProgramUniform1i(program, _impl->uniforms.slab_z, slab_z);
      glDispatchCompute(groupCount(grid.size.x), groupCount(grid.size.y), groupCount(layers));
      glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);

      const auto slab_samples = layer_samples * static_cast<std::size_t>(layers);
      const auto first_sample = layer_samples * static_cast<std::size_t>(slab_z);
      glGetNamedBufferSubData(
         _impl->distance_buffer, 0, static_cast<GLsizeiptr>(slab_samples * sizeof(float)), grid.values.data() + first_sample
      );
   }

   glUseProgram(0);
   return true;
}

std::optional<Bounds> VolumeSampler::findBounds(const GeneratedScene& scene, const Bounds& search_box, std::string& error)
{
   // a coarse pass over the whole search box, then the same number of samples over what it found
   const auto coarse = searchSurface(*this, scene, search_box, error);
   if (!coarse)
   {
      return std::nullopt;
   }
   return searchSurface(*this, scene, *coarse, error);
}
