#include "gpu/distancebake.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <glm/common.hpp>
#include <glm/vec3.hpp>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/embeddedfiles.h"
#include "core/workpieces.h"
#include "gpu/gl.h"
#include "gpu/programbuild.h"
#include "gpu/shaderprogram.h"
#include "gpu/volumetextures.h"

namespace
{
constexpr auto compute_header = "#version 450\n#line 1 1\n";
constexpr auto bake_main_line = "\n#line 1 2\n";

constexpr GLuint scene_parameter_binding = 0;
constexpr GLuint coarse_distance_binding = 1;
constexpr GLuint brick_list_binding = 2;
constexpr GLuint atlas_image_unit = 0;
constexpr GLuint uniform_block_binding = 4;  // matches bakeddistance.glsl
constexpr GLuint atlas_unit = 13;
constexpr GLuint index_unit = 14;
constexpr GLuint coarse_unit = 15;

constexpr int brick_intervals = 8;                  // samples per brick side minus one; matches both shaders
constexpr int brick_samples = brick_intervals + 1;  // the local work group size of distancebake.glsl
constexpr int brick_sample_count = brick_samples * brick_samples * brick_samples;
constexpr int max_texture_size = 2048;  // the least GL_MAX_3D_TEXTURE_SIZE OpenGL 4.5 guarantees
constexpr int max_slots_per_axis = max_texture_size / brick_samples;
constexpr int max_coarse_cells_per_axis = 512;

// the finest sample spacing tried is this share of the box's longest side; a coarser one is used when the bricks
// would not fit the sample budget
constexpr float finest_spacing_share = 1.0f / 1024.0f;
constexpr float min_spacing_mm = 0.02f;
constexpr std::size_t max_atlas_samples = std::size_t{64} * 1024 * 1024;  // 128 MiB at 16 bits a sample
constexpr int max_sizing_attempts = 4;

// map() of a scene is not always an exact distance (blends, deformations): a coarse cell's bound allows for it
// changing this much faster than the distance from its centre
constexpr float lipschitz_slack = 1.25f;
// a ray computes the scene itself closer than this many sample spacings to a surface; the stored value may be off by
// about one spacing (the error)
constexpr float band_spacings = 3.0f;
constexpr float error_spacings = 1.0f;
constexpr int margin_cells = 2;  // empty coarse cells around the box, so the lookup outside the grid stays simple

// limits on one dispatch, so no single submission trips the driver's timeout
constexpr std::size_t max_coarse_samples_per_dispatch = std::size_t{1} << 20;
constexpr std::size_t max_bricks_per_dispatch = 1024;
constexpr std::size_t first_coarse_samples_per_dispatch = std::size_t{1} << 15;
constexpr std::size_t first_bricks_per_dispatch = 32;

struct Uniforms
{
   GLint pass = -1;
   GLint origin = -1;
   GLint cell_size = -1;
   GLint slab_offset = -1;
   GLint slab_size = -1;
   GLint first_brick = -1;
   GLint atlas_bricks = -1;
};

// the uniform block of bakeddistance.glsl, std140
struct BlockData
{
   std::array<float, 4> origin_cell{};
   std::array<int, 4> cells{};
   std::array<int, 4> atlas_bricks{};
   std::array<float, 4> limits{};
};

GLuint groupCount(int samples)
{
   return static_cast<GLuint>((samples + brick_samples - 1) / brick_samples);
}

void deleteTexture(GLuint& texture)
{
   if (texture != 0)
   {
      glDeleteTextures(1, &texture);
      texture = 0;
   }
}

GLuint create3dTexture(GLenum format, glm::ivec3 size, GLenum filter)
{
   GLuint texture = 0;
   glCreateTextures(GL_TEXTURE_3D, 1, &texture);
   glTextureStorage3D(texture, 1, format, size.x, size.y, size.z);
   glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(filter));
   glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(filter));
   glTextureParameteri(texture, GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_CLAMP_TO_EDGE));
   glTextureParameteri(texture, GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_CLAMP_TO_EDGE));
   glTextureParameteri(texture, GL_TEXTURE_WRAP_R, static_cast<GLint>(GL_CLAMP_TO_EDGE));
   return texture;
}

/// the coarse grid of one sizing attempt
struct CoarseGrid
{
   glm::vec3 origin{0.0f};
   glm::ivec3 cells{0};
   float cell_size = 0.0f;
   std::vector<float> distances;  //!< at cell centres, x fastest

   std::size_t count() const
   {
      return static_cast<std::size_t>(cells.x) * static_cast<std::size_t>(cells.y) * static_cast<std::size_t>(cells.z);
   }
};
}  // namespace

struct DistanceBake::Impl
{
   std::unordered_map<std::string, ShaderProgram> programs;  //!< by scene code
   ProgramBuild build;                                       //!< a program building in the background (see bake's wait)
   std::string build_code;                                   //!< the scene code it is built from
   Uniforms uniforms;
   GLuint parameter_buffer = 0;
   GLuint coarse_buffer = 0;
   std::size_t coarse_capacity = 0;
   GLuint brick_buffer = 0;
   GLuint block_buffer = 0;
   GLuint atlas = 0;
   GLuint index = 0;
   GLuint coarse = 0;
   BlockData block;
   Statistics statistics;

   const ShaderProgram* prepare(const GeneratedScene& scene, bool wait, std::string& error);
   void sampleCoarse(GLuint program, CoarseGrid& grid);
   void release();
};

const ShaderProgram* DistanceBake::Impl::prepare(const GeneratedScene& scene, bool wait, std::string& error)
{
   auto found = programs.find(scene.code);
   if (found == programs.end())
   {
      if (!build.isStarted() || (build_code != scene.code))
      {
         const auto bake_main = embeddedText("shaders/distancebake.glsl");
         build.startCompute({compute_header, scene.code, bake_main_line, bake_main});
         build_code = scene.code;
      }
      if (!wait && !build.isReady())
      {
         return nullptr;
      }
      ShaderProgram program;
      if (!build.finish(program, error))
      {
         return nullptr;
      }
      // one program at a time: a bake follows the scene the viewport shows
      programs.clear();
      found = programs.emplace(scene.code, std::move(program)).first;
      const auto& built = found->second;
      uniforms.pass = built.uniformLocation("u_pass");
      uniforms.origin = built.uniformLocation("u_origin");
      uniforms.cell_size = built.uniformLocation("u_cell_size");
      uniforms.slab_offset = built.uniformLocation("u_slab_offset");
      uniforms.slab_size = built.uniformLocation("u_slab_size");
      uniforms.first_brick = built.uniformLocation("u_first_brick");
      uniforms.atlas_bricks = built.uniformLocation("u_atlas_bricks");
   }

   static const float unused_parameter = 0.0f;
   const auto* data = scene.parameters.empty() ? &unused_parameter : scene.parameters.data();
   const auto count = std::max<std::size_t>(scene.parameters.size(), 1);
   glNamedBufferData(parameter_buffer, static_cast<GLsizeiptr>(count * sizeof(float)), data, GL_DYNAMIC_DRAW);
   return &found->second;
}

void DistanceBake::Impl::sampleCoarse(GLuint program, CoarseGrid& grid)
{
   const auto layer = static_cast<std::size_t>(grid.cells.x) * static_cast<std::size_t>(grid.cells.y);
   const auto slab_layers = std::clamp<std::size_t>(max_coarse_samples_per_dispatch / layer, 1, grid.cells.z);
   const auto slab_capacity = layer * slab_layers;
   WorkPieces slabs(
      {.least = 1, .first = std::max<std::size_t>(first_coarse_samples_per_dispatch / layer, 1), .most = slab_layers, .growth = 4}
   );
   if (slab_capacity > coarse_capacity)
   {
      glNamedBufferData(coarse_buffer, static_cast<GLsizeiptr>(slab_capacity * sizeof(float)), nullptr, GL_DYNAMIC_READ);
      coarse_capacity = slab_capacity;
   }
   grid.distances.resize(grid.count());

   glProgramUniform1i(program, uniforms.pass, 0);
   glProgramUniform3f(program, uniforms.origin, grid.origin.x, grid.origin.y, grid.origin.z);
   glProgramUniform1f(program, uniforms.cell_size, grid.cell_size);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, coarse_distance_binding, coarse_buffer);
   for (int z = 0, layers = 0; z < grid.cells.z; z += layers)
   {
      layers = std::min(static_cast<int>(slabs.size()), grid.cells.z - z);
      const auto started = std::chrono::steady_clock::now();
      glProgramUniform3i(program, uniforms.slab_offset, 0, 0, z);
      glProgramUniform3i(program, uniforms.slab_size, grid.cells.x, grid.cells.y, layers);
      glUseProgram(program);
      glDispatchCompute(groupCount(grid.cells.x), groupCount(grid.cells.y), groupCount(layers));
      glUseProgram(0);
      glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
      glGetNamedBufferSubData(
         coarse_buffer,
         0,
         static_cast<GLsizeiptr>(layer * static_cast<std::size_t>(layers) * sizeof(float)),
         grid.distances.data() + layer * static_cast<std::size_t>(z)
      );
      slabs.finished(static_cast<std::size_t>(layers), started);
   }
}

void DistanceBake::Impl::release()
{
   deleteTexture(atlas);
   deleteTexture(index);
   deleteTexture(coarse);
}

DistanceBake::DistanceBake() : _impl(new Impl)
{
}

DistanceBake::~DistanceBake()
{
   _impl->release();
   for (auto* buffer : {&_impl->parameter_buffer, &_impl->coarse_buffer, &_impl->brick_buffer, &_impl->block_buffer})
   {
      if (*buffer != 0)
      {
         glDeleteBuffers(1, buffer);
      }
   }
   delete _impl;
}

bool DistanceBake::initialize(std::string& error)
{
   if (!loadGlFunctions(error))
   {
      error = "OpenGL functions missing: " + error;
      return false;
   }
   glCreateBuffers(1, &_impl->parameter_buffer);
   glCreateBuffers(1, &_impl->coarse_buffer);
   glCreateBuffers(1, &_impl->brick_buffer);
   glCreateBuffers(1, &_impl->block_buffer);
   clear();
   return true;
}

bool DistanceBake::bake(const GeneratedScene& scene, const Bounds& box, bool wait, std::string& error, bool endless)
{
   const auto start = std::chrono::steady_clock::now();
   const auto* program = _impl->prepare(scene, wait, error);
   if (program == nullptr)
   {
      return false;
   }
   clear();
   VolumeTextures::shared().bind(scene);
   const auto program_id = program->id();
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, scene_parameter_binding, _impl->parameter_buffer);

   const auto extent = glm::max(box.max - box.min, glm::vec3(0.0f));
   const auto longest = std::max({extent.x, extent.y, extent.z, 1.0f});
   auto spacing = std::max(longest * finest_spacing_share, min_spacing_mm);

   CoarseGrid grid;
   std::vector<std::array<int, 4>> bricks;
   bool fits = false;
   for (int attempt = 0; attempt < max_sizing_attempts; ++attempt)
   {
      grid.cell_size = spacing * static_cast<float>(brick_intervals);
      const auto margin = grid.cell_size * static_cast<float>(margin_cells);
      const auto size = extent + 2.0f * margin;
      grid.cells = glm::max(glm::ivec3(glm::ceil(size / grid.cell_size)), glm::ivec3(1));
      const auto largest = std::max({grid.cells.x, grid.cells.y, grid.cells.z});
      if (largest > max_coarse_cells_per_axis)
      {
         spacing *= static_cast<float>(largest) / static_cast<float>(max_coarse_cells_per_axis) * 1.01f;
         continue;
      }
      grid.origin = box.min - glm::vec3(margin);
      _impl->sampleCoarse(program_id, grid);

      // a cell needs a brick when a point in it may lie within the band of a surface
      const auto half_diagonal = 0.5f * std::sqrt(3.0f) * grid.cell_size * lipschitz_slack;
      const auto band = band_spacings * spacing;
      bricks.clear();
      for (int z = 0; z < grid.cells.z; ++z)
      {
         for (int y = 0; y < grid.cells.y; ++y)
         {
            for (int x = 0; x < grid.cells.x; ++x)
            {
               const auto d = grid.distances[static_cast<std::size_t>(x + grid.cells.x * (y + grid.cells.y * z))];
               if (std::abs(d) < half_diagonal + band)
               {
                  bricks.push_back({x, y, z, static_cast<int>(bricks.size())});
               }
            }
         }
      }
      const auto samples = bricks.size() * brick_sample_count;
      const auto max_slots = static_cast<std::size_t>(max_slots_per_axis) * max_slots_per_axis * max_slots_per_axis;
      if ((samples <= max_atlas_samples) && (bricks.size() <= max_slots))
      {
         fits = true;
         break;
      }
      // the bricks lie on the surfaces, so their count falls with the square of the spacing
      spacing *= std::sqrt(static_cast<float>(samples) / static_cast<float>(max_atlas_samples)) * 1.05f;
      bricks.clear();
   }
   if (!fits)
   {
      error = "the scene is too large to store its distance field";
      return false;
   }

   // the coarse store: a bound on the distance in cells without a brick, the brick slot in the others
   const auto half_diagonal = 0.5f * std::sqrt(3.0f) * grid.cell_size * lipschitz_slack;
   std::vector<float> coarse_values(grid.count());
   std::vector<int> slots(grid.count(), -1);
   for (std::size_t i = 0; i < grid.count(); ++i)
   {
      const auto d = grid.distances[i];
      coarse_values[i] = (d > 0.0f) ? (d - half_diagonal) : (d + half_diagonal);
   }
   for (const auto& brick : bricks)
   {
      slots[static_cast<std::size_t>(brick[0] + grid.cells.x * (brick[1] + grid.cells.y * brick[2]))] = brick[3];
   }
   _impl->coarse = create3dTexture(GL_R32F, grid.cells, GL_NEAREST);
   glTextureSubImage3D(_impl->coarse, 0, 0, 0, 0, grid.cells.x, grid.cells.y, grid.cells.z, GL_RED, GL_FLOAT, coarse_values.data());
   _impl->index = create3dTexture(GL_R32I, grid.cells, GL_NEAREST);
   glTextureSubImage3D(_impl->index, 0, 0, 0, 0, grid.cells.x, grid.cells.y, grid.cells.z, GL_RED_INTEGER, GL_INT, slots.data());

   // the atlas: brick slots in a box about as deep as it is wide
   const auto brick_count = std::max<std::size_t>(bricks.size(), 1);
   glm::ivec3 slots_per_axis;
   slots_per_axis.x = std::min(max_slots_per_axis, static_cast<int>(std::ceil(std::cbrt(static_cast<double>(brick_count)))));
   slots_per_axis.y =
      std::min(max_slots_per_axis, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(brick_count) / slots_per_axis.x))));
   slots_per_axis.z = static_cast<int>((brick_count + slots_per_axis.x * slots_per_axis.y - 1) / (slots_per_axis.x * slots_per_axis.y));
   _impl->atlas = create3dTexture(GL_R16F, slots_per_axis * brick_samples, GL_LINEAR);

   if (!bricks.empty())
   {
      glNamedBufferData(_impl->brick_buffer, static_cast<GLsizeiptr>(bricks.size() * sizeof(bricks[0])), bricks.data(), GL_DYNAMIC_DRAW);
      glBindBufferBase(GL_SHADER_STORAGE_BUFFER, brick_list_binding, _impl->brick_buffer);
      glBindImageTexture(atlas_image_unit, _impl->atlas, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_R16F);
      glProgramUniform1i(program_id, _impl->uniforms.pass, 1);
      glProgramUniform3i(program_id, _impl->uniforms.atlas_bricks, slots_per_axis.x, slots_per_axis.y, slots_per_axis.z);
      glUseProgram(program_id);
      WorkPieces pieces({.least = 1, .first = first_bricks_per_dispatch, .most = max_bricks_per_dispatch, .growth = 4});
      for (std::size_t first = 0, count = 0; first < bricks.size(); first += count)
      {
         count = std::min(pieces.size(), bricks.size() - first);
         const auto started = std::chrono::steady_clock::now();
         glProgramUniform1i(program_id, _impl->uniforms.first_brick, static_cast<GLint>(first));
         glDispatchCompute(static_cast<GLuint>(count), 1, 1);
         glFinish();
         pieces.finished(count, started);
      }
      glUseProgram(0);
      glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
      glBindImageTexture(atlas_image_unit, 0, 0, GL_TRUE, 0, GL_WRITE_ONLY, GL_R16F);
   }
   glFinish();

   auto& block = _impl->block;
   block.origin_cell = {grid.origin.x, grid.origin.y, grid.origin.z, grid.cell_size};
   block.cells = {grid.cells.x, grid.cells.y, grid.cells.z, 1};
   block.atlas_bricks = {slots_per_axis.x, slots_per_axis.y, slots_per_axis.z, 0};
   block.limits = {
      band_spacings * spacing, error_spacings * spacing, grid.cell_size * static_cast<float>(margin_cells), endless ? 1.0f : 0.0f
   };
   glNamedBufferData(_impl->block_buffer, sizeof(block), &block, GL_DYNAMIC_DRAW);

   _impl->statistics.sample_spacing_mm = spacing;
   _impl->statistics.bricks = bricks.size();
   _impl->statistics.coarse_cells = grid.count();
   _impl->statistics.seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
   return true;
}

void DistanceBake::clear()
{
   _impl->release();
   _impl->block = {};
   _impl->statistics = {};
   glNamedBufferData(_impl->block_buffer, sizeof(_impl->block), &_impl->block, GL_DYNAMIC_DRAW);
}

bool DistanceBake::isFilled() const
{
   return _impl->block.cells[3] != 0;
}

const DistanceBake::Statistics& DistanceBake::statistics() const
{
   return _impl->statistics;
}

void DistanceBake::bind() const
{
   glBindBufferBase(GL_UNIFORM_BUFFER, uniform_block_binding, _impl->block_buffer);
   glBindTextureUnit(atlas_unit, _impl->atlas);
   glBindTextureUnit(index_unit, _impl->index);
   glBindTextureUnit(coarse_unit, _impl->coarse);
}
