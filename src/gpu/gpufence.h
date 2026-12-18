#ifndef GPUFENCE_H
#define GPUFENCE_H

struct GLsyncObject;

/// \brief marks a point in the GL command stream, to find out without waiting whether the GPU got past it.
/// Owns the GL sync object; movable, not copyable.
class GpuFence
{
public:
   GpuFence() = default;
   ~GpuFence();
   GpuFence(const GpuFence&) = delete;
   GpuFence& operator=(const GpuFence&) = delete;
   GpuFence(GpuFence&& other) noexcept;
   GpuFence& operator=(GpuFence&& other) noexcept;

   /// \brief marks the commands issued so far; replaces an earlier mark.
   void place();

   /// \brief returns true while a mark is placed.
   bool isPlaced() const;

   /// \brief returns true once the GPU finished every command before the mark; then the mark is gone.
   /// \param wait waits for the GPU instead of returning false
   bool reached(bool wait);

private:
   void release();

   GLsyncObject* _sync = nullptr;
};

#endif  // GPUFENCE_H
