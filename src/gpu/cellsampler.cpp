#include "gpu/cellsampler.h"

#include <algorithm>
#include <glm/vec4.hpp>
#include <utility>

#include "gpu/gl.h"

namespace
{
constexpr auto compute_header = "#version 450\n#line 1 1\n";
constexpr auto sampler_main_line = "\n#line 1 2\n";

constexpr GLuint parameter_binding = 0;  // the scene code reads its parameters here
constexpr GLuint distance_binding = 1;
constexpr GLuint cell_binding = 2;

// samples per dispatch; keeps each dispatch short, well below the driver's timeout
constexpr std::size_t max_dispatch_samples = std::size_t{1} << 21;
constexpr int group_size = 64;  // matches local_size_x in cell_sampler_code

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

uniform int u_first_sample;  // first child of this dispatch
uniform int u_sample_count;  // children of all cells
uniform int u_split;         // children per cell along each axis

void main()
{
   int index = u_first_sample + int(gl_GlobalInvocationID.x);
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

// grows a buffer to hold at least count items of item_size bytes; its old content is dropped
void reserve(GLuint buffer, std::size_t& capacity, std::size_t count, std::size_t item_size, GLenum usage)
{
   if (count > capacity)
   {
      glNamedBufferData(buffer, static_cast<GLsizeiptr>(count * item_size), nullptr, usage);
      capacity = count;
   }
}
}  // namespace

CellBuffers::CellBuffers()
{
   glCreateBuffers(1, &_parameters);
   glCreateBuffers(1, &_cells);
   glCreateBuffers(1, &_distances);
}

CellBuffers::~CellBuffers()
{
   release();
}

CellBuffers::CellBuffers(CellBuffers&& other) noexcept
    : _parameters(std::exchange(other._parameters, 0)),
      _cells(std::exchange(other._cells, 0)),
      _distances(std::exchange(other._distances, 0)),
      _cell_capacity(std::exchange(other._cell_capacity, 0)),
      _distance_capacity(std::exchange(other._distance_capacity, 0))
{
}

CellBuffers& CellBuffers::operator=(CellBuffers&& other) noexcept
{
   if (this != &other)
   {
      release();
      _parameters = std::exchange(other._parameters, 0);
      _cells = std::exchange(other._cells, 0);
      _distances = std::exchange(other._distances, 0);
      _cell_capacity = std::exchange(other._cell_capacity, 0);
      _distance_capacity = std::exchange(other._distance_capacity, 0);
   }
   return *this;
}

void CellBuffers::setParameters(const std::vector<float>& parameters)
{
   // an empty buffer cannot be bound, so a scene without parameters still gets one float
   static const float unused_parameter = 0.0f;
   const auto* data = parameters.empty() ? &unused_parameter : parameters.data();
   const auto count = std::max<std::size_t>(parameters.size(), 1);
   glNamedBufferData(_parameters, static_cast<GLsizeiptr>(count * sizeof(float)), data, GL_DYNAMIC_DRAW);
}

void CellBuffers::readDistances(std::size_t count, std::vector<float>& distances) const
{
   distances.resize(count);
   glGetNamedBufferSubData(_distances, 0, static_cast<GLsizeiptr>(count * sizeof(float)), distances.data());
}

void CellBuffers::release()
{
   for (auto* buffer : {&_parameters, &_cells, &_distances})
   {
      if (*buffer != 0)
      {
         glDeleteBuffers(1, buffer);
         *buffer = 0;
      }
   }
   _cell_capacity = 0;
   _distance_capacity = 0;
}

void CellSampler::startBuild(ProgramBuild& build, const std::string& scene_code)
{
   build.startCompute({compute_header, scene_code, sampler_main_line, cell_sampler_code});
}

bool CellSampler::take(ProgramBuild& build, std::string& log)
{
   ShaderProgram program;
   if (!build.finish(program, log))
   {
      return false;
   }
   take(std::move(program));
   return true;
}

void CellSampler::take(ShaderProgram program)
{
   _program = std::move(program);
   _first_sample = _program.uniformLocation("u_first_sample");
   _sample_count = _program.uniformLocation("u_sample_count");
   _split = _program.uniformLocation("u_split");
}

bool CellSampler::isValid() const
{
   return _program.isValid();
}

void CellSampler::dispatch(const BoundsRefinement& refinement, CellBuffers& buffers) const
{
   const auto& cells = refinement.cells();
   const auto samples = refinement.sampleCount();
   std::vector<glm::vec4> packed(cells.size());
   for (std::size_t i = 0; i < cells.size(); ++i)
   {
      packed[i] = glm::vec4(cells[i].centre, cells[i].size);
   }
   reserve(buffers._cells, buffers._cell_capacity, packed.size(), sizeof(glm::vec4), GL_DYNAMIC_DRAW);
   glNamedBufferSubData(buffers._cells, 0, static_cast<GLsizeiptr>(packed.size() * sizeof(glm::vec4)), packed.data());
   reserve(buffers._distances, buffers._distance_capacity, samples, sizeof(float), GL_DYNAMIC_READ);

   const auto program = _program.id();
   glProgramUniform1i(program, _sample_count, static_cast<GLint>(samples));
   glProgramUniform1i(program, _split, refinement.split());
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, parameter_binding, buffers._parameters);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, distance_binding, buffers._distances);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, cell_binding, buffers._cells);
   glUseProgram(program);
   for (std::size_t first = 0; first < samples; first += max_dispatch_samples)
   {
      const auto count = std::min(max_dispatch_samples, samples - first);
      glProgramUniform1i(program, _first_sample, static_cast<GLint>(first));
      glDispatchCompute(static_cast<GLuint>((count + group_size - 1) / group_size), 1, 1);
   }
   glUseProgram(0);
   glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
}
