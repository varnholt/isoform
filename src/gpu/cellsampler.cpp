#include "gpu/cellsampler.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <glm/vec4.hpp>
#include <limits>
#include <utility>

#include "gpu/gl.h"
#include "gpu/glportable.h"
#include "gpu/glversion.h"

namespace
{
constexpr auto compute_header = "#version 450\n#line 1 1\n";
constexpr auto sampler_main_line = "\n#line 1 2\n";

constexpr GLuint parameter_binding = 0;  // the scene code reads its parameters here
constexpr GLuint distance_binding = 1;
constexpr GLuint cell_binding = 2;
constexpr GLuint finish_binding = 3;

// mapped once for good and kept in step with the GPU's writes, so reading needs no call to the driver
constexpr GLbitfield read_mapping = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
constexpr GLbitfield write_mapping = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
// a level whose finish number has not shown up after this long is checked with the driver instead, in case a driver
// does not keep the mapped memory in step on its own
constexpr std::chrono::seconds finish_number_patience{5};

// samples per dispatch, each sent on its own; short even when one distance of a long scene takes a microsecond. The
// editor does not wait for these, so their size cannot follow from the time the last one took.
constexpr std::size_t max_dispatch_samples = std::size_t{1} << 17;
constexpr int group_size = 64;  // matches local_size_x in cell_sampler_code

// evaluates map() at the centres of the children of a list of cells; cell i of the list is (centre, size)
constexpr auto cell_sampler_code = R"(
layout(std430, binding = 2) readonly buffer Cells
{
   vec4 cells[];
};

uniform int u_first_sample;  // first child of this dispatch
uniform int u_sample_count;  // children of all cells
uniform int u_split;         // children per cell along each axis
uniform int u_finish;        // not 0: only write this number, after the level's samples

// the centre of child sample index
vec3 childCentre(int index)
{
   int per_cell = u_split * u_split * u_split;
   vec4 cell = cells[index / per_cell];
   int child = index % per_cell;
   ivec3 k = ivec3(child % u_split, (child / u_split) % u_split, child / (u_split * u_split));
   float child_size = cell.w / float(u_split);
   return cell.xyz - vec3(0.5 * cell.w) + (vec3(k) + 0.5) * child_size;
}

#ifdef ISOFORM_GL41
// OpenGL 4.1 has no compute shaders: one point per sample, its output captured in order (glportable::capturePoints)
out float sampled;

void main()
{
   sampled = map(childCentre(u_first_sample + gl_VertexID));
}
#else
layout(local_size_x = 64) in;

layout(std430, binding = 1) writeonly buffer SampledDistances
{
   float distances[];
};

layout(std430, binding = 3) writeonly buffer Finish
{
   int finish;
};

void main()
{
   if (u_finish != 0)
   {
      finish = u_finish;
      return;
   }
   int index = u_first_sample + int(gl_GlobalInvocationID.x);
   if (index >= u_sample_count)
   {
      return;
   }
   distances[index] = map(childCentre(index));
}
#endif
)";

// replaces a buffer by one of the given size, mapped for good with the given access
void* createMapped(GLuint& buffer, std::size_t size, GLbitfield access, const void* content = nullptr)
{
   // the driver frees an old buffer once the GPU is done with it
   if (buffer != 0)
   {
      glDeleteBuffers(1, &buffer);
   }
   const auto bytes = static_cast<GLsizeiptr>(size);
   glCreateBuffers(1, &buffer);
   glNamedBufferStorage(buffer, bytes, content, access);
   return glMapNamedBufferRange(buffer, 0, bytes, access);
}
}  // namespace

CellBuffers::CellBuffers()
{
   glCreateBuffers(1, &_parameters);
   // OpenGL 4.1 cannot keep a buffer mapped while the GPU uses it: the level's buffers are written and read through
   // the driver, and a fence tells when a level is done
   if (glversion::isPortable())
   {
      glCreateBuffers(1, &_cells);
      glCreateBuffers(1, &_distances);
      return;
   }
   // 0 means "sample", so it is never a finish number
   const int no_finish = 0;
   _finish_data = static_cast<const int*>(createMapped(_finish, sizeof(int), read_mapping, &no_finish));
}

CellBuffers::~CellBuffers()
{
   release();
}

CellBuffers::CellBuffers(CellBuffers&& other) noexcept
    : _parameters(std::exchange(other._parameters, 0)),
      _cells(std::exchange(other._cells, 0)),
      _distances(std::exchange(other._distances, 0)),
      _finish(std::exchange(other._finish, 0)),
      _cell_data(std::exchange(other._cell_data, nullptr)),
      _distance_data(std::exchange(other._distance_data, nullptr)),
      _finish_data(std::exchange(other._finish_data, nullptr)),
      _finish_mark(std::exchange(other._finish_mark, 0)),
      _queued(std::exchange(other._queued, false)),
      _queued_at(other._queued_at),
      _fence(std::exchange(other._fence, nullptr)),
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
      _finish = std::exchange(other._finish, 0);
      _cell_data = std::exchange(other._cell_data, nullptr);
      _distance_data = std::exchange(other._distance_data, nullptr);
      _finish_data = std::exchange(other._finish_data, nullptr);
      _finish_mark = std::exchange(other._finish_mark, 0);
      _queued = std::exchange(other._queued, false);
      _queued_at = other._queued_at;
      _fence = std::exchange(other._fence, nullptr);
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

bool CellBuffers::isFinished(bool wait)
{
   if (!_queued)
   {
      return true;
   }
   if (_fence != nullptr)
   {
      // a second at a time, so a driver that limits the wait does not end it early
      constexpr GLuint64 one_second = 1000000000;
      for (;;)
      {
         const auto state = glClientWaitSync(_fence, GL_SYNC_FLUSH_COMMANDS_BIT, wait ? one_second : 0);
         if ((state == GL_ALREADY_SIGNALED) || (state == GL_CONDITION_SATISFIED) || (state == GL_WAIT_FAILED))
         {
            break;
         }
         if (!wait)
         {
            return false;
         }
      }
      glDeleteSync(_fence);
      _fence = nullptr;
      _queued = false;
      return true;
   }
   // the GPU writes the number after the last distance
   const auto written = *static_cast<const volatile int*>(_finish_data);
   std::atomic_thread_fence(std::memory_order_acquire);
   const bool late = (Clock::now() - _queued_at) > finish_number_patience;
   if ((written != _finish_mark) && !wait && !late)
   {
      return false;
   }
   if (written != _finish_mark)
   {
      // waits for everything queued; coherent mapped memory then holds the GPU's writes
      glFinish();
   }
   _queued = false;
   return true;
}

void CellBuffers::readDistances(std::size_t count, std::vector<float>& distances)
{
   isFinished(true);
   distances.resize(count);
   if (_distance_data == nullptr)
   {
      glGetNamedBufferSubData(_distances, 0, static_cast<GLsizeiptr>(count * sizeof(float)), distances.data());
      return;
   }
   std::memcpy(distances.data(), _distance_data, count * sizeof(float));
}

void CellBuffers::queueLevel(const std::vector<BoundsRefinement::Cell>& cells, std::size_t samples)
{
   // the last level was read, so the GPU no longer needs these cells; only a measurement that was dropped before its
   // level was read may still sample them, and its distances are never used
   if (glversion::isPortable())
   {
      std::vector<glm::vec4> data(std::max<std::size_t>(cells.size(), 1));
      for (std::size_t i = 0; i < cells.size(); ++i)
      {
         data[i] = glm::vec4(cells[i].centre, cells[i].size);
      }
      glNamedBufferData(_cells, static_cast<GLsizeiptr>(data.size() * sizeof(glm::vec4)), data.data(), GL_DYNAMIC_DRAW);
      if (samples > _distance_capacity)
      {
         glNamedBufferData(_distances, static_cast<GLsizeiptr>(samples * sizeof(float)), nullptr, GL_DYNAMIC_READ);
         _distance_capacity = samples;
      }
      return;
   }
   if (cells.size() > _cell_capacity)
   {
      _cell_data = static_cast<glm::vec4*>(createMapped(_cells, cells.size() * sizeof(glm::vec4), write_mapping));
      _cell_capacity = cells.size();
   }
   for (std::size_t i = 0; i < cells.size(); ++i)
   {
      _cell_data[i] = glm::vec4(cells[i].centre, cells[i].size);
   }
   if (samples > _distance_capacity)
   {
      _distance_data = static_cast<const float*>(createMapped(_distances, samples * sizeof(float), read_mapping));
      _distance_capacity = samples;
   }
}

int CellBuffers::markFinish()
{
   _finish_mark = (_finish_mark == std::numeric_limits<int>::max()) ? 1 : (_finish_mark + 1);
   _queued = true;
   _queued_at = Clock::now();
   if (glversion::isPortable())
   {
      _fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
   }
   return _finish_mark;
}

void CellBuffers::release()
{
   // deleting a buffer also ends its mapping
   for (auto* buffer : {&_parameters, &_cells, &_distances, &_finish})
   {
      if (*buffer != 0)
      {
         glDeleteBuffers(1, buffer);
         *buffer = 0;
      }
   }
   if (_fence != nullptr)
   {
      glDeleteSync(_fence);
      _fence = nullptr;
   }
   _cell_data = nullptr;
   _distance_data = nullptr;
   _finish_data = nullptr;
   _queued = false;
   _cell_capacity = 0;
   _distance_capacity = 0;
}

void CellSampler::startBuild(ProgramBuild& build, const std::string& scene_code)
{
   // on OpenGL 4.1 the program writes this instead (see ProgramBuild::startCompute)
   build.startCompute({compute_header, scene_code, sampler_main_line, cell_sampler_code}, {"sampled"});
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
   _finish = _program.uniformLocation("u_finish");
}

bool CellSampler::isValid() const
{
   return _program.isValid();
}

void CellSampler::dispatch(const BoundsRefinement& refinement, CellBuffers& buffers) const
{
   const auto samples = refinement.sampleCount();
   buffers.queueLevel(refinement.cells(), samples);

   const auto program = _program.id();
   glProgramUniform1i(program, _sample_count, static_cast<GLint>(samples));
   glProgramUniform1i(program, _split, refinement.split());
   glProgramUniform1i(program, _finish, 0);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, parameter_binding, buffers._parameters);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, distance_binding, buffers._distances);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, cell_binding, buffers._cells);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, finish_binding, buffers._finish);
   if (glversion::isPortable())
   {
      for (std::size_t first = 0; first < samples; first += max_dispatch_samples)
      {
         const auto count = std::min(max_dispatch_samples, samples - first);
         glProgramUniform1i(program, _first_sample, static_cast<GLint>(first));
         glportable::capturePoints(
            program,
            buffers._distances,
            static_cast<GLintptr>(first * sizeof(float)),
            static_cast<GLsizeiptr>(count * sizeof(float)),
            static_cast<int>(count)
         );
      }
      buffers.markFinish();
      glFlush();
      return;
   }
   glUseProgram(program);
   for (std::size_t first = 0; first < samples; first += max_dispatch_samples)
   {
      const auto count = std::min(max_dispatch_samples, samples - first);
      glProgramUniform1i(program, _first_sample, static_cast<GLint>(first));
      glDispatchCompute(static_cast<GLuint>((count + group_size - 1) / group_size), 1, 1);
      glFlush();
   }
   // the barrier makes the finish number wait for every distance written above
   glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
   glProgramUniform1i(program, _finish, buffers.markFinish());
   glDispatchCompute(1, 1, 1);
   glUseProgram(0);
   // sends the work on its way now: nothing else may do that before the finish number is looked for
   glFlush();
}
