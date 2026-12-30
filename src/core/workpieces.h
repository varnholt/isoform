#ifndef WORKPIECES_H
#define WORKPIECES_H

#include <chrono>
#include <cstddef>

/// \brief sizes the pieces a long GPU job is split into, so that none keeps the GPU busy for long.
/// Windows resets the graphics driver when one piece takes about two seconds. Nothing is known about a scene before its
/// first piece, so the job starts small; the pieces grow while they are quick and shrink at once when one is slow.
class WorkPieces
{
public:
   struct Limits
   {
      std::size_t least = 1;  ///< never split further
      std::size_t first = 1;
      std::size_t most = 1;
      std::size_t growth = 2;  ///< how many times larger than the last piece the next may be
   };

   explicit WorkPieces(const Limits& limits);

   /// \brief returns how many units the next piece should hold; the caller cuts it at the end of its work.
   std::size_t size() const;

   /// \brief learns from a piece that the GPU has finished.
   void finished(std::size_t units, float milliseconds);
   void finished(std::size_t units, std::chrono::steady_clock::time_point started);

private:
   Limits _limits;
   std::size_t _size;
};

#endif  // WORKPIECES_H
