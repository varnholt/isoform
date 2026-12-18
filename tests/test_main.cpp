#include <cstdio>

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

int main()
{
   for (const auto& test : testCases())
   {
      const auto failed_before = failedCheckCount();
      test.run();
      std::printf("%s %s\n", (failedCheckCount() == failed_before) ? "ok  " : "FAIL", test.name);
   }
   std::printf("%zu tests, %d failed checks\n", testCases().size(), failedCheckCount());
   return (failedCheckCount() == 0) ? 0 : 1;
}
