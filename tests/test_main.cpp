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

/// \brief runs all tests, or with an argument only those whose name contains it.
int main(int argc, char** argv)
{
   const std::string wanted = (argc > 1) ? argv[1] : "";
   using Clock = std::chrono::steady_clock;
   const auto start = Clock::now();
   for (const auto& test : testCases())
   {
      if (std::string(test.name).find(wanted) == std::string::npos)
      {
         continue;
      }
      const auto failed_before = failedCheckCount();
      const auto test_start = Clock::now();
      test.run();
      const auto ms = std::chrono::duration<double, std::milli>(Clock::now() - test_start).count();
      std::printf("%s %7.1f ms %s\n", (failedCheckCount() == failed_before) ? "ok  " : "FAIL", ms, test.name);
   }
   const auto total_ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
   std::printf("%zu tests, %d failed checks, %.0f ms\n", testCases().size(), failedCheckCount(), total_ms);
   return (failedCheckCount() == 0) ? 0 : 1;
}
