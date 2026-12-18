#include "gpu/cellsamplercache.h"

#include <algorithm>

namespace
{
// programs kept; more than the distinct object codes of a big scene, so opening one does not build anything twice
constexpr std::size_t max_entries = 256;
}  // namespace

const CellSampler* CellSamplerCache::find(const std::string& code, bool wait, std::string& error)
{
   auto found = _entries.find(code);
   if (found == _entries.end())
   {
      if (_entries.size() >= max_entries)
      {
         dropOldest();
      }
      found = _entries.emplace(code, Entry{}).first;
      CellSampler::startBuild(found->second.build, code);
   }
   auto& entry = found->second;
   entry.last_use = ++_use_counter;
   if (entry.build.isStarted() && (wait || entry.build.isReady()))
   {
      entry.sampler.take(entry.build, entry.error);
   }
   error = entry.error;
   return entry.sampler.isValid() ? &entry.sampler : nullptr;
}

void CellSamplerCache::clear()
{
   _entries.clear();
}

void CellSamplerCache::dropOldest()
{
   const auto oldest = std::min_element(
      _entries.begin(), _entries.end(), [](const auto& a, const auto& b) { return a.second.last_use < b.second.last_use; }
   );
   _entries.erase(oldest);
}
