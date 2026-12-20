#include "gpu/cellsamplercache.h"

#include <algorithm>
#include <utility>

namespace
{
// programs kept; more than the distinct object codes of a big scene, so opening one does not build anything twice
constexpr std::size_t max_entries = 256;
}  // namespace

bool CellSamplerCache::enableWorker()
{
   _worker = _compiler.enableWorker();
   return _worker;
}

void CellSamplerCache::collectWorker()
{
   auto result = _compiler.poll();
   if (!result)
   {
      return;
   }
   const auto found = _entries.find(result->code);
   if (found == _entries.end())
   {
      return;
   }
   auto& entry = found->second;
   // A blocking caller may have already filled the same entry while this job ran.
   if (entry.sampler.isValid() || !entry.error.empty())
   {
      return;
   }
   if (result->program.isValid())
   {
      entry.sampler.take(std::move(result->program));
   }
   else
   {
      entry.error = result->log.empty() ? "Cell sampler did not link" : std::move(result->log);
   }
}

const CellSampler* CellSamplerCache::find(const std::string& code, bool wait, std::string& error)
{
   if (_worker && _compiler.isBusy())
   {
      collectWorker();
   }
   auto found = _entries.find(code);
   if (found == _entries.end())
   {
      if (_entries.size() >= max_entries)
      {
         dropOldest();
      }
      found = _entries.emplace(code, Entry{}).first;
   }
   auto& entry = found->second;
   entry.last_use = ++_use_counter;
   if (!entry.sampler.isValid() && entry.error.empty() && !entry.build.isStarted())
   {
      if (_worker && !wait)
      {
         // Every active measurement retries each frame. Start only one job, so edits
         // do not leave a queue of obsolete compiles behind.
         if (!_compiler.isBusy())
         {
            _compiler.request(code);
            collectWorker();
         }
      }
      else
      {
         CellSampler::startBuild(entry.build, code);
      }
   }
   if (entry.build.isStarted() && (wait || entry.build.isReady()))
   {
      entry.sampler.take(entry.build, entry.error);
   }
   error = entry.error;
   return entry.sampler.isValid() ? &entry.sampler : nullptr;
}

void CellSamplerCache::clear()
{
   _compiler.cancel();
   _entries.clear();
}

void CellSamplerCache::dropOldest()
{
   const auto oldest = std::min_element(
      _entries.begin(), _entries.end(), [](const auto& a, const auto& b) { return a.second.last_use < b.second.last_use; }
   );
   _entries.erase(oldest);
}
