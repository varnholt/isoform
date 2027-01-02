#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "check.h"

std::vector<TestCase>& testCases()
{
   static std::vector<TestCase> cases;
   return cases;
}

int& failedCheckCount()
{
   static int count = 0;
   return count;
}

namespace
{
/// \brief gives this run a temp folder of its own, so runs at the same time do not remove each other's files.
class OwnTempFolder
{
public:
   OwnTempFolder()
   {
      const auto base = std::filesystem::temp_directory_path();
      auto number = std::chrono::system_clock::now().time_since_epoch().count();
      do
      {
         _folder = base / ("isoform_tests_" + std::to_string(number++));
      } while (!std::filesystem::create_directory(_folder));  // false when another run has it
#ifdef _WIN32
      _wputenv_s(L"TMP", _folder.c_str());
#else
      setenv("TMPDIR", _folder.c_str(), 1);
#endif
   }

   ~OwnTempFolder()
   {
      std::error_code error;
      std::filesystem::remove_all(_folder, error);
   }

   OwnTempFolder(const OwnTempFolder&) = delete;
   OwnTempFolder& operator=(const OwnTempFolder&) = delete;

private:
   std::filesystem::path _folder;
};
}  // namespace

/// \brief runs all tests; with an argument only those whose name contains it, or every nth of them: 2/4 runs the second,
/// sixth, tenth, ... so four processes can share the work.
int main(int argc, char** argv)
{
   std::string wanted = (argc > 1) ? argv[1] : "";
   size_t share = 1;
   size_t shares = 1;
   if (std::sscanf(wanted.c_str(), "%zu/%zu", &share, &shares) == 2)
   {
      if ((share < 1) || (share > shares))
      {
         std::printf("no such share: %s\n", wanted.c_str());
         return 1;
      }
      wanted.clear();
   }
   const OwnTempFolder own_temp_folder;
   size_t number = 0;
   size_t ran = 0;
   using Clock = std::chrono::steady_clock;
   const auto start = Clock::now();
   for (const auto& test : testCases())
   {
      if ((std::string(test.name).find(wanted) == std::string::npos) || (number++ % shares != share - 1))
      {
         continue;
      }
      ++ran;
      const auto failed_before = failedCheckCount();
      const auto test_start = Clock::now();
      test.run();
      const auto ms = std::chrono::duration<double, std::milli>(Clock::now() - test_start).count();
      std::printf("%s %7.1f ms %s\n", (failedCheckCount() == failed_before) ? "ok  " : "FAIL", ms, test.name);
   }
   const auto total_ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
   std::printf("%zu tests, %d failed checks, %.0f ms\n", ran, failedCheckCount(), total_ms);
   return (failedCheckCount() == 0) ? 0 : 1;
}
