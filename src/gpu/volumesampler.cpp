#include "gpu/volumesampler.h"

#include <algorithm>
#include <optional>
#include <unordered_map>
#include <vector>

#include "core/boundsrefinement.h"
#include "core/embeddedfiles.h"
#include "gpu/cellsampler.h"
#include "gpu/cellsamplercache.h"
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

// compiled scenes kept, so measuring objects one after another does not recompile each time
constexpr std::size_t max_cached_scenes = 32;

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
}  // namespace

struct VolumeSampler::Impl
{
   /// the programs built from one scene code
   struct CompiledScene
   {
      ShaderProgram grid_program;
      SamplerUniforms grid_uniforms;
      uint64_t last_use = 0;
   };

   std::unordered_map<std::string, CompiledScene> compiled;
   uint64_t use_counter = 0;
   GLuint parameter_buffer = 0;
   GLuint distance_buffer = 0;
   std::size_t distance_capacity = 0;  //!< floats the distance buffer holds
   CellSamplerCache cell_programs;
   std::optional<CellBuffers> cell_buffers;  //!< created with the GL objects

   CompiledScene* prepare(const GeneratedScene& scene, std::string& error);
   void reserveDistances(std::size_t count);
};

VolumeSampler::Impl::CompiledScene* VolumeSampler::Impl::prepare(const GeneratedScene& scene, std::string& error)
{
   auto found = compiled.find(scene.code);
   if (found == compiled.end())
   {
      const auto sampler_main = embeddedText("shaders/volumesample.glsl");
      CompiledScene built;
      if (!built.grid_program.buildCompute({compute_header, scene.code, sampler_main_line, sampler_main}, error))
      {
         return nullptr;
      }
      built.grid_uniforms.origin = built.grid_program.uniformLocation("u_origin");
      built.grid_uniforms.cell_size = built.grid_program.uniformLocation("u_cell_size");
      built.grid_uniforms.slab_size = built.grid_program.uniformLocation("u_slab_size");
      built.grid_uniforms.slab_z = built.grid_program.uniformLocation("u_slab_z");

      if (compiled.size() >= max_cached_scenes)
      {
         const auto oldest = std::min_element(
            compiled.begin(), compiled.end(), [](const auto& a, const auto& b) { return a.second.last_use < b.second.last_use; }
         );
         compiled.erase(oldest);
      }
      found = compiled.emplace(scene.code, std::move(built)).first;
   }
   found->second.last_use = ++use_counter;

   // an empty buffer cannot be bound, so a scene without parameters still gets one float
   static const float unused_parameter = 0.0f;
   const auto* data = scene.parameters.empty() ? &unused_parameter : scene.parameters.data();
   const auto count = std::max<std::size_t>(scene.parameters.size(), 1);
   glNamedBufferData(parameter_buffer, static_cast<GLsizeiptr>(count * sizeof(float)), data, GL_DYNAMIC_DRAW);
   return &found->second;
}

void VolumeSampler::Impl::reserveDistances(std::size_t count)
{
   if (count > distance_capacity)
   {
      glNamedBufferData(distance_buffer, static_cast<GLsizeiptr>(count * sizeof(float)), nullptr, GL_DYNAMIC_READ);
      distance_capacity = count;
   }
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
   _impl->cell_buffers.emplace();
   return true;
}

bool VolumeSampler::sample(const GeneratedScene& scene, DistanceGrid& grid, std::string& error)
{
   if ((grid.size.x <= 0) || (grid.size.y <= 0) || (grid.size.z <= 0))
   {
      error = "the grid has no samples";
      return false;
   }
   const auto* compiled_scene = _impl->prepare(scene, error);
   if (compiled_scene == nullptr)
   {
      return false;
   }

   const auto layer_samples = static_cast<std::size_t>(grid.size.x) * static_cast<std::size_t>(grid.size.y);
   const auto slab_layers = static_cast<int>(std::clamp<std::size_t>(max_slab_samples / layer_samples, 1, grid.size.z));
   const auto slab_capacity = layer_samples * static_cast<std::size_t>(slab_layers);
   _impl->reserveDistances(slab_capacity);

   grid.values.resize(layer_samples * static_cast<std::size_t>(grid.size.z));

   const auto program = compiled_scene->grid_program.id();
   glProgramUniform3f(program, compiled_scene->grid_uniforms.origin, grid.origin.x, grid.origin.y, grid.origin.z);
   glProgramUniform1f(program, compiled_scene->grid_uniforms.cell_size, grid.cell_size);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, scene_parameter_binding, _impl->parameter_buffer);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, distance_binding, _impl->distance_buffer);
   glUseProgram(program);

   for (int slab_z = 0; slab_z < grid.size.z; slab_z += slab_layers)
   {
      const auto layers = std::min(slab_layers, grid.size.z - slab_z);
      glProgramUniform3i(program, compiled_scene->grid_uniforms.slab_size, grid.size.x, grid.size.y, layers);
      glProgramUniform1i(program, compiled_scene->grid_uniforms.slab_z, slab_z);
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
   BoundsRefinement refinement(search_box);
   if (refinement.isDone())
   {
      return std::nullopt;
   }
   const auto* sampler = _impl->cell_programs.find(scene.code, true, error);
   if (sampler == nullptr)
   {
      return std::nullopt;
   }
   auto& buffers = *_impl->cell_buffers;
   buffers.setParameters(scene.parameters);
   std::vector<float> distances;
   while (!refinement.isDone())
   {
      sampler->dispatch(refinement, buffers);
      buffers.readDistances(refinement.sampleCount(), distances);
      refinement.feed(distances);
   }
   return refinement.result();
}
