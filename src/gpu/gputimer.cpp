#include "gpu/gputimer.h"

#include "gpu/gl.h"

namespace
{
constexpr double nanoseconds_per_millisecond = 1e6;
}

GpuTimer::~GpuTimer()
{
   if (_queries[0] != 0)
   {
      glDeleteQueries(query_count, _queries.data());
   }
}

bool GpuTimer::begin()
{
   if (_queries[0] == 0)
   {
      glCreateQueries(GL_TIME_ELAPSED, query_count, _queries.data());
   }
   if (_pending[_next])
   {
      return false;
   }
   glBeginQuery(GL_TIME_ELAPSED, _queries[_next]);
   _running = true;
   return true;
}

void GpuTimer::end()
{
   if (!_running)
   {
      return;
   }
   glEndQuery(GL_TIME_ELAPSED);
   _running = false;
   _pending[_next] = true;
   _next = (_next + 1) % query_count;
}

std::optional<float> GpuTimer::poll()
{
   if (!_pending[_oldest])
   {
      return std::nullopt;
   }
   GLint available = 0;
   glGetQueryObjectiv(_queries[_oldest], GL_QUERY_RESULT_AVAILABLE, &available);
   if (available == 0)
   {
      return std::nullopt;
   }
   GLuint64 nanoseconds = 0;
   glGetQueryObjectui64v(_queries[_oldest], GL_QUERY_RESULT, &nanoseconds);
   _pending[_oldest] = false;
   _oldest = (_oldest + 1) % query_count;
   return static_cast<float>(static_cast<double>(nanoseconds) / nanoseconds_per_millisecond);
}
