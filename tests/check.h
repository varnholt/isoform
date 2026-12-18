#ifndef CHECK_H
#define CHECK_H

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

/// \brief a registered test case.
struct TestCase
{
   const char* name;
   std::function<void()> run;
};

/// \brief returns all registered tests.
std::vector<TestCase>& testCases();

/// \brief counts failed checks of the running program.
int& failedCheckCount();

/// \brief registers a test function at start-up.
struct TestRegistration
{
   TestRegistration(const char* name, std::function<void()> run)
   {
      testCases().push_back({name, std::move(run)});
   }
};

#define TEST_CASE_CONCAT_INNER(a, b) a##b
#define TEST_CASE_CONCAT(a, b) TEST_CASE_CONCAT_INNER(a, b)
#define TEST_CASE(name)                                                              \
   static void name();                                                               \
   static const TestRegistration TEST_CASE_CONCAT(registration_, name)(#name, name); \
   static void name()

#define CHECK(condition)                                                      \
   do                                                                         \
   {                                                                          \
      if (!(condition))                                                       \
      {                                                                       \
         std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition); \
         ++failedCheckCount();                                                \
      }                                                                       \
   } while (false)

#endif  // CHECK_H
