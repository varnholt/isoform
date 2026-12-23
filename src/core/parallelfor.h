#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <thread>
#include <vector>

/// \brief runs work(i) for every i in [0, count), spread over the processor's cores.
///
/// A portable stand-in for std::for_each(std::execution::par, ...): Apple's standard library has no parallel
/// algorithms, and libstdc++ only runs them in parallel when TBB is linked. Work items are handed out one at a time,
/// so uneven items (empty bricks next to full ones) still keep every thread busy.
template <typename Work>
void parallelFor(std::size_t count, const Work& work)
{
   if (count == 0)
   {
      return;
   }

   const auto hardware = static_cast<std::size_t>(std::max(1u, std::thread::hardware_concurrency()));
   const auto thread_count = std::min(hardware, count);
   if (thread_count == 1)
   {
      for (std::size_t i = 0; i < count; ++i)
      {
         work(i);
      }
      return;
   }

   std::atomic<std::size_t> next{0};
   const auto drain = [&]()
   {
      for (auto i = next.fetch_add(1); i < count; i = next.fetch_add(1))
      {
         work(i);
      }
   };

   std::vector<std::thread> helpers;
   helpers.reserve(thread_count - 1);
   for (std::size_t t = 1; t < thread_count; ++t)
   {
      helpers.emplace_back(drain);
   }
   drain();
   for (auto& helper : helpers)
   {
      helper.join();
   }
}
