#include <chrono>
#include <cstdio>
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
