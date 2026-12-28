#pragma once

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>

/// \brief notes when the editor reaches a stage of its start (first frame, first model picture, full quality), so a
/// first start can be timed. Only active when ISOFORM_STARTUP_TIMES names a file; each stage is written once, as
/// "<stage> <milliseconds since the process started the editor>".
namespace startuptimes
{
inline const auto started = std::chrono::steady_clock::now();

inline void mark(const char* stage)
{
   static const char* path = std::getenv("ISOFORM_STARTUP_TIMES");
   static std::set<std::string> written;
   if ((path == nullptr) || !written.insert(stage).second)
   {
      return;
   }
   const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
   if (FILE* file = std::fopen(path, "a"))
   {
      std::fprintf(file, "%s %.0f\n", stage, ms);
      std::fclose(file);
   }
}
}  // namespace startuptimes
