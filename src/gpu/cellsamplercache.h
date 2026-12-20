#ifndef CELLSAMPLERCACHE_H
#define CELLSAMPLERCACHE_H

#include <cstdint>
#include <string>
#include <unordered_map>

#include "gpu/cellsampler.h"
#include "gpu/latestshaderbuild.h"
#include "gpu/programbuild.h"

/// \brief the cell sampler programs of recently measured scene codes, built in the background.
///
/// Objects that differ only in values share their code, so one program serves them all, and an object whose values
/// change while it is dragged needs no new program.
class CellSamplerCache
{
public:
   /// Use one shared context for interactive requests on drivers without parallel compilation.
   bool enableWorker();
   /// \brief returns the program for this scene code once it is built, starting the build the first time.
   /// \param wait waits for the build instead of returning nothing while it runs
   /// \param error set when the code does not build; nothing is returned then
   const CellSampler* find(const std::string& code, bool wait, std::string& error);

   /// \brief drops every program and build.
   void clear();

private:
   struct Entry
   {
      ProgramBuild build;
      CellSampler sampler;
      std::string error;
      std::uint64_t last_use = 0;
   };

   void dropOldest();
   void collectWorker();

   LatestShaderBuild _compiler{CellSampler::startBuild, 0.0f};
   bool _worker = false;

   std::unordered_map<std::string, Entry> _entries;
   std::uint64_t _use_counter = 0;
};

#endif  // CELLSAMPLERCACHE_H
