#include "gpu/gpufence.h"

#include <utility>

#include "gpu/gl.h"

namespace
{
// how long a waiting check waits at most, in nanoseconds; far longer than any measuring step
constexpr GLuint64 wait_timeout_ns = 10'000'000'000ull;
}  // namespace

GpuFence::~GpuFence()
{
   release();
}

GpuFence::GpuFence(GpuFence&& other) noexcept : _sync(std::exchange(other._sync, nullptr))
{
}

GpuFence& GpuFence::operator=(GpuFence&& other) noexcept
{
   if (this != &other)
   {
      release();
      _sync = std::exchange(other._sync, nullptr);
   }
   return *this;
}

void GpuFence::place()
{
   release();
   _sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
}

bool GpuFence::isPlaced() const
{
   return _sync != nullptr;
}

bool GpuFence::reached(bool wait)
{
   if (_sync == nullptr)
   {
      return true;
   }
   // the flush makes sure the commands reach the GPU at all, so an unwaited check cannot wait forever
   const auto status = glClientWaitSync(_sync, GL_SYNC_FLUSH_COMMANDS_BIT, wait ? wait_timeout_ns : 0);
   const bool done = (status == GL_ALREADY_SIGNALED) || (status == GL_CONDITION_SATISFIED) || (status == GL_WAIT_FAILED);
   if (done)
   {
      release();
   }
   return done;
}

void GpuFence::release()
{
   if (_sync != nullptr)
   {
      glDeleteSync(_sync);
      _sync = nullptr;
   }
}
