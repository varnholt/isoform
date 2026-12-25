#include <thread>

#include "check.h"
#include "core/backgroundjob.h"

// the interface polls a job every frame: no result before the work ends, the result exactly once after it
TEST_CASE(stoppedJobHandsBackItsResultOnce)
{
   BackgroundJob<int> job;
   CHECK(!job.isRunning());
   CHECK(!job.takeResult().has_value());

   job.start(
      [](StopToken token)
      {
         while (!token.stopRequested())
         {
            std::this_thread::yield();
         }
         return 7;
      }
   );
   CHECK(job.isRunning());
   CHECK(!job.takeResult().has_value());
   job.requestStop();
   std::optional<int> result;
   while (!result)
   {
      result = job.takeResult();
   }
   CHECK(*result == 7);
   CHECK(job.stopRequested());
   CHECK(!job.isRunning());
   CHECK(!job.takeResult().has_value());
}
