#include "gpu/gpureadback.h"

#include <atomic>
#include <utility>

#include "gpu/gl.h"

namespace
{
constexpr GLbitfield read_mapping = GL_MAP_READ_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;

// a result whose number has not shown up after this long is fetched by waiting for the GPU, in case a driver does not
// keep the mapped memory in step on its own
constexpr std::chrono::seconds patience{2};

std::size_t markOffset(std::size_t bytes)
{
   return (bytes + sizeof(GLuint) - 1) / sizeof(GLuint) * sizeof(GLuint);
}
}  // namespace

GpuReadback::GpuReadback(std::size_t bytes) : _bytes(bytes)
{
}

GpuReadback::~GpuReadback()
{
   release();
}

GpuReadback::GpuReadback(GpuReadback&& other) noexcept
    : _bytes(other._bytes),
      _buffer(std::exchange(other._buffer, 0)),
      _data(std::exchange(other._data, nullptr)),
      _mark(other._mark),
      _queued(std::exchange(other._queued, false)),
      _queued_at(other._queued_at)
{
}

GpuReadback& GpuReadback::operator=(GpuReadback&& other) noexcept
{
   if (this != &other)
   {
      release();
      _bytes = other._bytes;
      _buffer = std::exchange(other._buffer, 0);
      _data = std::exchange(other._data, nullptr);
      _mark = other._mark;
      _queued = std::exchange(other._queued, false);
      _queued_at = other._queued_at;
   }
   return *this;
}

unsigned int GpuReadback::buffer()
{
   if (_buffer == 0)
   {
      const auto size = static_cast<GLsizeiptr>(markOffset(_bytes) + sizeof(GLuint));
      glCreateBuffers(1, &_buffer);
      glNamedBufferStorage(_buffer, size, nullptr, read_mapping);
      _data = glMapNamedBufferRange(_buffer, 0, size, read_mapping);
   }
   return _buffer;
}

void GpuReadback::queued()
{
   // 0 is what a fresh buffer may hold, so it is never a mark
   _mark = (_mark == 0xffffffffu) ? 1u : (_mark + 1u);
   const GLuint mark = _mark;
   // queued after the caller's copies, so the number lands after their bytes
   glClearNamedBufferSubData(
      buffer(), GL_R32UI, static_cast<GLintptr>(markOffset(_bytes)), sizeof(GLuint), GL_RED_INTEGER, GL_UNSIGNED_INT, &mark
   );
   _queued = true;
   _queued_at = Clock::now();
}

bool GpuReadback::isQueued() const
{
   return _queued;
}

void GpuReadback::drop()
{
   _queued = false;
}

const void* GpuReadback::poll()
{
   if (!_queued || (_data == nullptr))
   {
      return nullptr;
   }
   const auto* mark = reinterpret_cast<const volatile GLuint*>(static_cast<const char*>(_data) + markOffset(_bytes));
   if (*mark != _mark)
   {
      if ((Clock::now() - _queued_at) < patience)
      {
         return nullptr;
      }
      // waits for everything queued; coherent mapped memory then holds the GPU's writes
      glFinish();
   }
   std::atomic_thread_fence(std::memory_order_acquire);
   _queued = false;
   return _data;
}

void GpuReadback::release()
{
   // deleting a buffer also ends its mapping
   if (_buffer != 0)
   {
      glDeleteBuffers(1, &_buffer);
      _buffer = 0;
   }
   _data = nullptr;
   _queued = false;
}
