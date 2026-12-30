#include "gpu/volumesampler.h"

#include <algorithm>
#include <chrono>
#include <glm/geometric.hpp>
#include <glm/vec4.hpp>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/boundsrefinement.h"
#include "core/embeddedfiles.h"
#include "core/workpieces.h"
#include "gpu/cellsampler.h"
#include "gpu/cellsamplercache.h"
#include "gpu/gl.h"
#include "gpu/glportable.h"
#include "gpu/glversion.h"
#include "gpu/shaderprogram.h"
#include "gpu/volumetextures.h"

namespace
{
// a cut-off search cube grows by this factor at a time, up to this side length (as the viewport's bounds search)
constexpr float search_growth = 4.0f;
constexpr float max_search_side_mm = 512000.0f;

constexpr auto compute_header = "#version 450\n#line 1 1\n";
constexpr auto sampler_main_line = "\n#line 1 2\n";

constexpr GLuint scene_parameter_binding = 0;
constexpr GLuint distance_binding = 1;
constexpr GLuint crossing_edge_binding = 1;
constexpr GLuint crossing_binding = 2;
constexpr int crossing_group_size = 64;  // matches local_size in shaders/surfacecrossing.glsl
// edges per dispatch, so no single dispatch runs long enough to trip the driver's timeout
constexpr std::size_t max_crossings_per_dispatch = std::size_t{256} * 1024;
constexpr std::size_t first_crossings_per_dispatch = std::size_t{8} * 1024;
// steps of the root search along an edge; each halves the bracket at least by the 5% safeguard, usually far more
constexpr int crossing_steps = 12;
// the normal is measured over this share of a cell, and at least this many millimetres
constexpr float normal_step_share = 0.01f;
constexpr float min_normal_step_mm = 0.001f;
constexpr int work_group_size = 8;  // matches local_size in shaders/volumesample.glsl
// what the OpenGL 4.1 forms of the programs write (see ProgramBuild::startCompute)
const std::vector<const char*> sample_outputs = {"sampled"};
const std::vector<const char*> crossing_outputs = {"crossing_point", "crossing_normal"};

// one slab holds at most this many samples (32 MiB of floats), so even a 512^3 grid needs little GPU memory
// and no single dispatch runs long enough to trip the driver's timeout
constexpr std::size_t max_slab_samples = std::size_t{8} * 1024 * 1024;
constexpr std::size_t first_slab_samples = std::size_t{256} * 1024;

// compiled scenes kept, so measuring objects one after another does not recompile each time
constexpr std::size_t max_cached_scenes = 32;

struct SamplerUniforms
{
   GLint origin = -1;
   GLint cell_size = -1;
   GLint slab_size = -1;
};

GLuint groupCount(int samples)
{
   return static_cast<GLuint>((samples + work_group_size - 1) / work_group_size);
}

Bounds grownSearchCube(const Bounds& cube)
{
   const auto centre = 0.5f * (cube.min + cube.max);
   const auto half_side = 0.5f * search_growth * (cube.max.x - cube.min.x);
   return {centre - glm::vec3(half_side), centre + glm::vec3(half_side)};
}
}  // namespace

struct VolumeSampler::Impl
{
   /// the programs built from one scene code
   struct CompiledScene
   {
      ShaderProgram grid_program;
      SamplerUniforms grid_uniforms;
      ShaderProgram crossing_program;   //!< built when the first mesh of this code needs it
      ShaderProgram object_id_program;  //!< built when the first object id grid of this code needs it
      uint64_t last_use = 0;
   };

   std::unordered_map<std::string, CompiledScene> compiled;
   uint64_t use_counter = 0;
   GLuint parameter_buffer = 0;
   GLuint distance_buffer = 0;
   std::size_t distance_capacity = 0;  //!< floats the distance buffer holds
   GLuint crossing_edge_buffer = 0;
   GLuint crossing_buffer = 0;
   CellSamplerCache cell_programs;
   std::optional<CellBuffers> cell_buffers;  //!< created with the GL objects

   CompiledScene* prepare(const GeneratedScene& scene, std::string& error);
   void reserveDistances(std::size_t count);
   void sampleGrid(const ShaderProgram& program, const SamplerUniforms& uniforms, const DistanceGrid& grid, std::vector<float>& values);
};

VolumeSampler::Impl::CompiledScene* VolumeSampler::Impl::prepare(const GeneratedScene& scene, std::string& error)
{
   auto found = compiled.find(scene.code);
   if (found == compiled.end())
   {
      const auto sampler_main = embeddedText("shaders/volumesample.glsl");
      CompiledScene built;
      if (!built.grid_program.buildCompute({compute_header, scene.code, sampler_main_line, sampler_main}, error, sample_outputs))
      {
         return nullptr;
      }
      built.grid_uniforms.origin = built.grid_program.uniformLocation("u_origin");
      built.grid_uniforms.cell_size = built.grid_program.uniformLocation("u_cell_size");
      built.grid_uniforms.slab_size = built.grid_program.uniformLocation("u_slab_size");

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
   VolumeTextures::shared().bind(scene);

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

void VolumeSampler::Impl::sampleGrid(
   const ShaderProgram& program,
   const SamplerUniforms& uniforms,
   const DistanceGrid& grid,
   std::vector<float>& values
)
{
   const auto layer_samples = static_cast<std::size_t>(grid.size.x) * static_cast<std::size_t>(grid.size.y);
   const auto slab_layers = std::clamp<std::size_t>(max_slab_samples / layer_samples, 1, grid.size.z);
   const auto slab_capacity = layer_samples * slab_layers;
   WorkPieces slabs({.least = 1, .first = std::max<std::size_t>(first_slab_samples / layer_samples, 1), .most = slab_layers, .growth = 4});
   reserveDistances(slab_capacity);

   values.resize(layer_samples * static_cast<std::size_t>(grid.size.z));

   const auto id = program.id();
   glProgramUniform1f(id, uniforms.cell_size, grid.cell_size);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, scene_parameter_binding, parameter_buffer);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, distance_binding, distance_buffer);

   for (int slab_z = 0, layers = 0; slab_z < grid.size.z; slab_z += layers)
   {
      layers = std::min(static_cast<int>(slabs.size()), grid.size.z - slab_z);
      const auto started = std::chrono::steady_clock::now();
      const auto origin_z = grid.origin.z + static_cast<float>(slab_z) * grid.cell_size;
      glProgramUniform3f(id, uniforms.origin, grid.origin.x, grid.origin.y, origin_z);
      glProgramUniform3i(id, uniforms.slab_size, grid.size.x, grid.size.y, layers);
      const auto slab_samples = layer_samples * static_cast<std::size_t>(layers);
      if (glversion::isPortable())
      {
         glportable::capturePoints(
            id, distance_buffer, 0, static_cast<GLsizeiptr>(slab_samples * sizeof(float)), static_cast<int>(slab_samples)
         );
      }
      else
      {
         glUseProgram(id);
         glDispatchCompute(groupCount(grid.size.x), groupCount(grid.size.y), groupCount(layers));
         glUseProgram(0);
         glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
      }

      const auto first_sample = layer_samples * static_cast<std::size_t>(slab_z);
      glGetNamedBufferSubData(distance_buffer, 0, static_cast<GLsizeiptr>(slab_samples * sizeof(float)), values.data() + first_sample);
      slabs.finished(static_cast<std::size_t>(layers), started);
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
   if (_impl->crossing_edge_buffer != 0)
   {
      glDeleteBuffers(1, &_impl->crossing_edge_buffer);
      glDeleteBuffers(1, &_impl->crossing_buffer);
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
   glCreateBuffers(1, &_impl->crossing_edge_buffer);
   glCreateBuffers(1, &_impl->crossing_buffer);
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
   _impl->sampleGrid(compiled_scene->grid_program, compiled_scene->grid_uniforms, grid, grid.values);
   return true;
}

bool VolumeSampler::sampleObjectIds(const GeneratedScene& scene, DistanceGrid& grid, std::string& error)
{
   if ((grid.size.x <= 0) || (grid.size.y <= 0) || (grid.size.z <= 0))
   {
      error = "the grid has no samples";
      return false;
   }
   auto* compiled_scene = _impl->prepare(scene, error);
   if (compiled_scene == nullptr)
   {
      return false;
   }
   auto& program = compiled_scene->object_id_program;
   if (!program.isValid())
   {
      const auto sampler_main = embeddedText("shaders/volumeobjectids.glsl");
      if (!program.buildCompute({compute_header, scene.code, sampler_main_line, sampler_main}, error, sample_outputs))
      {
         return false;
      }
   }
   SamplerUniforms uniforms;  //!< the id program has the same uniforms as the distance program
   uniforms.origin = program.uniformLocation("u_origin");
   uniforms.cell_size = program.uniformLocation("u_cell_size");
   uniforms.slab_size = program.uniformLocation("u_slab_size");
   _impl->sampleGrid(program, uniforms, grid, grid.values);
   return true;
}

bool VolumeSampler::measureCrossings(
   const GeneratedScene& scene,
   const std::vector<dualcontouring::GridEdge>& edges,
   std::vector<dualcontouring::Crossing>& crossings,
   std::string& error
)
{
   crossings.resize(edges.size());
   std::vector<std::size_t> measured;
   for (std::size_t i = 0; i < edges.size(); ++i)
   {
      if (edges[i].on_border)
      {
         crossings[i] = dualcontouring::estimate(edges[i]);
      }
      else
      {
         measured.push_back(i);
      }
   }
   if (measured.empty())
   {
      return true;
   }
   auto* compiled_scene = _impl->prepare(scene, error);
   if (compiled_scene == nullptr)
   {
      return false;
   }
   auto& program = compiled_scene->crossing_program;
   if (!program.isValid())
   {
      const auto crossing_main = embeddedText("shaders/surfacecrossing.glsl");
      if (!program.buildCompute({compute_header, scene.code, sampler_main_line, crossing_main}, error, crossing_outputs))
      {
         return false;
      }
   }
   const auto id = program.id();
   const auto cell_size = glm::length(edges[measured.front()].to - edges[measured.front()].from);
   glProgramUniform1i(id, program.uniformLocation("u_steps"), crossing_steps);
   glProgramUniform1f(id, program.uniformLocation("u_normal_step"), std::max(normal_step_share * cell_size, min_normal_step_mm));
   const auto count_location = program.uniformLocation("u_count");

   const auto chunk = std::min(measured.size(), max_crossings_per_dispatch);
   const auto bytes = static_cast<GLsizeiptr>(chunk * 2 * sizeof(glm::vec4));
   glNamedBufferData(_impl->crossing_edge_buffer, bytes, nullptr, GL_DYNAMIC_DRAW);
   glNamedBufferData(_impl->crossing_buffer, bytes, nullptr, GL_DYNAMIC_READ);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, scene_parameter_binding, _impl->parameter_buffer);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, crossing_edge_binding, _impl->crossing_edge_buffer);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, crossing_binding, _impl->crossing_buffer);

   std::vector<glm::vec4> data(chunk * 2);
   WorkPieces pieces({.least = crossing_group_size, .first = first_crossings_per_dispatch, .most = chunk, .growth = 4});
   for (std::size_t first = 0, count = 0; first < measured.size(); first += count)
   {
      count = std::min(pieces.size(), measured.size() - first);
      const auto started = std::chrono::steady_clock::now();
      for (std::size_t i = 0; i < count; ++i)
      {
         const auto& edge = edges[measured[first + i]];
         data[2 * i] = glm::vec4(edge.from, edge.from_value);
         data[2 * i + 1] = glm::vec4(edge.to, edge.to_value);
      }
      const auto used = static_cast<GLsizeiptr>(count * 2 * sizeof(glm::vec4));
      glNamedBufferSubData(_impl->crossing_edge_buffer, 0, used, data.data());
      glProgramUniform1i(id, count_location, static_cast<GLint>(count));
      if (glversion::isPortable())
      {
         glportable::capturePoints(id, _impl->crossing_buffer, 0, used, static_cast<int>(count));
      }
      else
      {
         glUseProgram(id);
         glDispatchCompute(static_cast<GLuint>((count + crossing_group_size - 1) / crossing_group_size), 1, 1);
         glUseProgram(0);
         glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
      }
      glGetNamedBufferSubData(_impl->crossing_buffer, 0, used, data.data());
      pieces.finished(count, started);
      for (std::size_t i = 0; i < count; ++i)
      {
         auto& crossing = crossings[measured[first + i]];
         crossing.position = glm::vec3(data[2 * i]);
         crossing.normal = glm::vec3(data[2 * i + 1]);
      }
   }
   return true;
}

bool VolumeSampler::mesh(const GeneratedScene& scene, DistanceGrid& grid, Mesh& mesh, std::string& error)
{
   if (!sample(scene, grid, error))
   {
      return false;
   }
   const auto edges = dualcontouring::crossingEdges(grid);
   std::vector<dualcontouring::Crossing> crossings;
   if (!measureCrossings(scene, edges, crossings, error))
   {
      return false;
   }
   mesh = dualcontouring::contour(grid, edges, crossings);
   return true;
}

bool VolumeSampler::printMesh(const GeneratedScene& scene, DistanceGrid& grid, Mesh& mesh, std::string& error, printmesh::Report* report)
{
   if (!sample(scene, grid, error))
   {
      return false;
   }
   const auto edges = printmesh::crossingEdges(grid, report);
   std::vector<dualcontouring::Crossing> crossings;
   if (!measureCrossings(scene, edges, crossings, error))
   {
      return false;
   }
   mesh = printmesh::contour(grid, edges, crossings, report);
   return true;
}

std::optional<Bounds> VolumeSampler::findBounds(const GeneratedScene& scene, const Bounds& search_box, std::string& error)
{
   const auto* sampler = _impl->cell_programs.find(scene.code, true, error);
   if (sampler == nullptr)
   {
      return std::nullopt;
   }
   auto& buffers = *_impl->cell_buffers;
   buffers.setParameters(scene.parameters);
   std::vector<float> distances;
   // the search box only guesses how far shapes reach from their origins; a shape that runs into its edge (a car
   // built at real size) is looked for again in a larger cube until it keeps clear of the edge
   for (Bounds cube = searchCube(search_box);; cube = grownSearchCube(cube))
   {
      BoundsRefinement refinement(cube);
      while (!refinement.isDone())
      {
         VolumeTextures::shared().bind(scene);
         sampler->dispatch(refinement, buffers);
         buffers.readDistances(refinement.sampleCount(), distances);
         refinement.feed(distances);
      }
      const auto& found = refinement.result();
      if (!found || !mayBeCutOff(*found, cube))
      {
         return found;
      }
      if ((cube.max.x - cube.min.x) >= max_search_side_mm)
      {
         error = "The surface reaches past the largest export area (" + std::to_string(static_cast<int>(max_search_side_mm / 1000.0f)) +
                 " m): a shape never ends (like a Half space that cuts nothing), or a code shape does not return a true "
                 "distance. Cut it to size with a box, or fix the shape's distance.";
         return std::nullopt;
      }
   }
}
