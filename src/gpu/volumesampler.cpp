#include "gpu/volumesampler.h"

#include <algorithm>
#include <cmath>
#include <glm/common.hpp>
#include <glm/vec4.hpp>
#include <glm/vector_relational.hpp>
#include <unordered_map>
#include <vector>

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

// findBounds starts with this many cells along each side of the search cube, then halves the cells of interest
constexpr int bounds_first_split = 32;
constexpr int bounds_later_split = 2;
// it stops once a cell is this fine compared to the box found so far, about 1.5 per cent
constexpr float bounds_resolution = 64.0f;
// before any point is known to be inside, the box may still be mostly halo, so it must get much finer than that
constexpr float bounds_resolution_without_inside = 1024.0f;
// and stops early, keeping the safe but looser box, when this many cells are still of interest
constexpr std::size_t bounds_max_cells = 1000000;
// samples per dispatch of the cell program; well below the work group limit of the driver
constexpr std::size_t max_cell_batch_samples = std::size_t{1} << 21;
constexpr int cell_group_size = 64;  // matches local_size_x in cell_sampler_code
// compiled scenes kept, so measuring objects one after another does not recompile each time
constexpr std::size_t max_cached_scenes = 32;

// half the diagonal of a unit cube: a cell holds surface only if its centre reads at most this many cell sizes
const float half_cell_diagonal = 0.5f * std::sqrt(3.0f);

constexpr GLuint cell_binding = 2;

// evaluates map() at the centres of the children of a list of cells; cell i of the list is (centre, size)
constexpr auto cell_sampler_code = R"(
layout(local_size_x = 64) in;

layout(std430, binding = 1) writeonly buffer SampledDistances
{
   float distances[];
};

layout(std430, binding = 2) readonly buffer Cells
{
   vec4 cells[];
};

uniform int u_sample_count;  // children in this batch
uniform int u_split;         // children per cell along each axis

void main()
{
   int index = int(gl_GlobalInvocationID.x);
   if (index >= u_sample_count)
   {
      return;
   }
   int per_cell = u_split * u_split * u_split;
   vec4 cell = cells[index / per_cell];
   int child = index % per_cell;
   ivec3 k = ivec3(child % u_split, (child / u_split) % u_split, child / (u_split * u_split));
   float child_size = cell.w / float(u_split);
   distances[index] = map(cell.xyz - vec3(0.5 * cell.w) + (vec3(k) + 0.5) * child_size);
}
)";

struct SamplerUniforms
{
   GLint origin = -1;
   GLint cell_size = -1;
   GLint slab_size = -1;
   GLint slab_z = -1;
};

struct CellUniforms
{
   GLint sample_count = -1;
   GLint split = -1;
};

/// a cube of space: centre and side length
struct Cell
{
   glm::vec3 centre{0.0f};
   float size = 0.0f;
};

GLuint groupCount(int samples)
{
   return static_cast<GLuint>((samples + work_group_size - 1) / work_group_size);
}

void include(std::optional<Bounds>& box, const glm::vec3& lo, const glm::vec3& hi)
{
   if (!box)
   {
      box = Bounds{lo, hi};
      return;
   }
   box->min = glm::min(box->min, lo);
   box->max = glm::max(box->max, hi);
}

bool inside(const Bounds& box, const glm::vec3& lo, const glm::vec3& hi)
{
   return glm::all(glm::greaterThanEqual(lo, box.min)) && glm::all(glm::lessThanEqual(hi, box.max));
}
}  // namespace

struct VolumeSampler::Impl
{
   /// the programs built from one scene code
   struct CompiledScene
   {
      ShaderProgram grid_program;
      SamplerUniforms grid_uniforms;
      ShaderProgram cell_program;  //!< built when findBounds first needs it
      CellUniforms cell_uniforms;
      uint64_t last_use = 0;
   };

   std::unordered_map<std::string, CompiledScene> compiled;
   uint64_t use_counter = 0;
   GLuint parameter_buffer = 0;
   GLuint distance_buffer = 0;
   GLuint cell_buffer = 0;
   std::size_t distance_capacity = 0;  //!< floats the distance buffer holds

   CompiledScene* prepare(const GeneratedScene& scene, std::string& error);
   bool prepareCells(const GeneratedScene& scene, CompiledScene& compiled_scene, std::string& error);
   void reserveDistances(std::size_t count);
   bool sampleCells(const GeneratedScene& scene, const std::vector<Cell>& cells, int split, std::vector<float>& values, std::string& error);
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

bool VolumeSampler::Impl::prepareCells(const GeneratedScene& scene, CompiledScene& compiled_scene, std::string& error)
{
   if (compiled_scene.cell_program.isValid())
   {
      return true;
   }
   if (!compiled_scene.cell_program.buildCompute({compute_header, scene.code, sampler_main_line, cell_sampler_code}, error))
   {
      return false;
   }
   compiled_scene.cell_uniforms.sample_count = compiled_scene.cell_program.uniformLocation("u_sample_count");
   compiled_scene.cell_uniforms.split = compiled_scene.cell_program.uniformLocation("u_split");
   return true;
}

void VolumeSampler::Impl::reserveDistances(std::size_t count)
{
   if (count > distance_capacity)
   {
      glNamedBufferData(distance_buffer, static_cast<GLsizeiptr>(count * sizeof(float)), nullptr, GL_DYNAMIC_READ);
      distance_capacity = count;
   }
}

bool VolumeSampler::Impl::sampleCells(
   const GeneratedScene& scene,
   const std::vector<Cell>& cells,
   int split,
   std::vector<float>& values,
   std::string& error
)
{
   auto* compiled_scene = prepare(scene, error);
   if ((compiled_scene == nullptr) || !prepareCells(scene, *compiled_scene, error))
   {
      return false;
   }
   const auto per_cell = static_cast<std::size_t>(split * split * split);
   const auto batch_cells = std::max<std::size_t>(max_cell_batch_samples / per_cell, 1);
   values.resize(cells.size() * per_cell);
   reserveDistances(std::min(cells.size(), batch_cells) * per_cell);

   const auto program = compiled_scene->cell_program.id();
   glProgramUniform1i(program, compiled_scene->cell_uniforms.split, split);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, scene_parameter_binding, parameter_buffer);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, distance_binding, distance_buffer);
   glUseProgram(program);
   for (std::size_t first = 0; first < cells.size(); first += batch_cells)
   {
      const auto count = std::min(batch_cells, cells.size() - first);
      std::vector<glm::vec4> packed(count);
      for (std::size_t i = 0; i < count; ++i)
      {
         packed[i] = glm::vec4(cells[first + i].centre, cells[first + i].size);
      }
      glNamedBufferData(cell_buffer, static_cast<GLsizeiptr>(count * sizeof(glm::vec4)), packed.data(), GL_DYNAMIC_DRAW);
      glBindBufferBase(GL_SHADER_STORAGE_BUFFER, cell_binding, cell_buffer);
      const auto samples = static_cast<int>(count * per_cell);
      glProgramUniform1i(program, compiled_scene->cell_uniforms.sample_count, samples);
      glDispatchCompute(static_cast<GLuint>((samples + cell_group_size - 1) / cell_group_size), 1, 1);
      glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
      glGetNamedBufferSubData(
         distance_buffer, 0, static_cast<GLsizeiptr>(static_cast<std::size_t>(samples) * sizeof(float)), values.data() + first * per_cell
      );
   }
   glUseProgram(0);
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
   if (_impl->cell_buffer != 0)
   {
      glDeleteBuffers(1, &_impl->cell_buffer);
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
   glCreateBuffers(1, &_impl->cell_buffer);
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
   const auto extent = search_box.max - search_box.min;
   const auto longest_side = std::max({extent.x, extent.y, extent.z});
   if (longest_side <= 0.0f)
   {
      return std::nullopt;
   }

   // Cells are refined while they may hold surface: a centre reading more than half the cell diagonal cannot have
   // surface in its cell, since map() never overstates the distance. That never loses thin parts, and unlike a
   // threshold on one coarse grid it does not keep the halo where a modifier like Twist shrinks far distances:
   // the halo gets thinner with every finer level. Centres reading below zero are inside, so the box holds them for
   // sure; cells within that box need no more work.
   std::vector<Cell> cells{{0.5f * (search_box.min + search_box.max), longest_side}};
   auto split = bounds_first_split;
   std::optional<Bounds> inner;
   std::vector<float> values;
   while (true)
   {
      if (!_impl->sampleCells(scene, cells, split, values, error))
      {
         return std::nullopt;
      }

      const auto per_cell = static_cast<std::size_t>(split * split * split);
      std::vector<Cell> candidates;
      for (std::size_t i = 0; i < values.size(); ++i)
      {
         const auto& parent = cells[i / per_cell];
         const auto child = static_cast<int>(i % per_cell);
         const glm::ivec3 k{child % split, (child / split) % split, child / (split * split)};
         const auto size = parent.size / static_cast<float>(split);
         const auto centre = parent.centre - glm::vec3(0.5f * parent.size) + (glm::vec3(k) + 0.5f) * size;
         if (values[i] <= 0.0f)
         {
            include(inner, centre, centre);
         }
         if (values[i] <= half_cell_diagonal * size)
         {
            candidates.push_back({centre, size});
         }
      }

      std::optional<Bounds> found = inner;
      std::vector<Cell> remaining;
      for (const auto& cell : candidates)
      {
         const auto lo = cell.centre - glm::vec3(0.5f * cell.size);
         const auto hi = cell.centre + glm::vec3(0.5f * cell.size);
         if (inner && inside(*inner, lo, hi))
         {
            continue;
         }
         include(found, lo, hi);
         remaining.push_back(cell);
      }
      if (!found)
      {
         return std::nullopt;
      }

      // the size of what is surely inside sets the precision, since the found box may still be mostly halo
      const auto found_extent = inner ? (inner->max - inner->min) : (found->max - found->min);
      const auto target =
         std::max({found_extent.x, found_extent.y, found_extent.z}) / (inner ? bounds_resolution : bounds_resolution_without_inside);
      if (remaining.empty() || (remaining.front().size <= target) || (remaining.size() > bounds_max_cells))
      {
         return found;
      }
      cells = std::move(remaining);
      split = bounds_later_split;
   }
}
