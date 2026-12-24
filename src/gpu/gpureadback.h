#ifndef GPUREADBACK_H
#define GPUREADBACK_H

#include <chrono>
#include <cstddef>

/// \brief brings a few bytes back from the GPU without asking the driver: the caller copies them into buffer() with GL
/// commands, queued() writes a number after them, and poll() returns the bytes once that number shows up in memory
/// mapped for good. Every question to the driver ("is the GPU done", "give me the data") waits for the frames queued
/// before it; this waits for nothing. Needs a current OpenGL context; owns its GL buffer; movable, not copyable.
class GpuReadback
{
public:
   explicit GpuReadback(std::size_t bytes = 0);
   ~GpuReadback();
   GpuReadback(const GpuReadback&) = delete;
   GpuReadback& operator=(const GpuReadback&) = delete;
   GpuReadback(GpuReadback&& other) noexcept;
   GpuReadback& operator=(GpuReadback&& other) noexcept;

   /// \brief returns the buffer the caller copies its bytes into, from offset 0; creates it on first use.
   unsigned int buffer();

   /// \brief marks the copies queued so far as one result; call after queueing them.
   void queued();

   /// \brief returns true while a result is on its way.
   bool isQueued() const;

   /// \brief forgets the result on its way; its bytes are never returned.
   void drop();

   /// \brief returns the bytes once the queued result has arrived, once; nullptr before.
   const void* poll();

private:
   using Clock = std::chrono::steady_clock;
   void release();

   std::size_t _bytes = 0;  //!< the caller's bytes; the number follows them
   unsigned int _buffer = 0;
   const void* _data = nullptr;
   unsigned int _mark = 0;  //!< the number of the last result queued
   bool _queued = false;
   Clock::time_point _queued_at;
};

#endif  // GPUREADBACK_H
