#include "core/workpieces.h"

#include <algorithm>

namespace
{

constexpr float piece_ms = 40.0f;  // short enough that the desktop stays usable

// quicker pieces are not worth telling apart: their time is mostly the wait for the GPU
constexpr float shortest_ms = 0.1f;

}  // namespace

WorkPieces::WorkPieces(const Limits& limits) : _limits(limits), _size(std::min(limits.first, limits.most))
{
}

std::size_t WorkPieces::size() const
{
   return _size;
}

void WorkPieces::finished(std::size_t units, float milliseconds)
{
   const auto fitting = static_cast<double>(units) * piece_ms / std::max(milliseconds, shortest_ms);
   const auto largest = std::min(_size * _limits.growth, _limits.most);
   _size = std::clamp(static_cast<std::size_t>(fitting), std::min(_limits.least, largest), largest);
}

void WorkPieces::finished(std::size_t units, std::chrono::steady_clock::time_point started)
{
   finished(units, std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - started).count());
}
