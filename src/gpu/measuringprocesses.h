#ifndef MEASURINGPROCESSES_H
#define MEASURINGPROCESSES_H

#include <condition_variable>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <vector>

#include "core/bounds.h"

/// \brief helper processes that measure the boxes of objects, so the editor never builds the measuring programs.
///
/// NVIDIA's driver finishes a program (a quarter of a second for a small object, seconds for a big group) in
/// whichever call first asks for its link status or uses it, and that call holds up every context of the process.
/// Neither parallel shader compile, nor a second context on a thread, nor a program binary built elsewhere keeps it
/// off the editor's frames. A helper process has its own driver, so it builds and runs the measuring program and only
/// hands back six numbers.
///
/// The helpers run this same program (see isHelper()), so the driver picks the same graphics chip. Windows only
/// for now; elsewhere start() starts nothing and measurements stay in the editor.
class MeasuringProcesses
{
public:
   enum class Outcome
   {
      Box,          //!< the object's box
      NoBox,        //!< empty, or a half space
      Failed,       //!< the code does not build; error says why
      Cancelled,    //!< stopped before a helper took it
      Unavailable,  //!< no helper runs or the helper broke: measure in the editor
   };

   struct Measured
   {
      Outcome outcome = Outcome::Unavailable;
      Bounds box;
      std::string error;
   };

   static MeasuringProcesses& shared();

   /// \brief returns true in a helper process started by start().
   static bool isHelper();

   /// \brief the helper's loop: measures requests from the standard input until it closes. Returns the exit code.
   static int runHelper();

   ~MeasuringProcesses();
   MeasuringProcesses(const MeasuringProcesses&) = delete;
   MeasuringProcesses& operator=(const MeasuringProcesses&) = delete;

   /// \brief starts this many helpers running this program; they create their OpenGL contexts meanwhile.
   void start(int count);

   /// \brief returns true when helpers were started and at least one still works.
   bool isAvailable() const;

   /// \brief measures the object whose map() the code holds, in the next free helper, waiting for one. Call from a
   /// worker thread: it waits for the helper's build and samples.
   Measured measure(const std::string& code, const std::vector<float>& parameters, std::stop_token stop);

private:
   struct Helper;

   MeasuringProcesses() = default;
   void release(Helper* helper, bool works);

   mutable std::mutex _mutex;
   std::condition_variable_any _changed;
   std::vector<std::unique_ptr<Helper>> _helpers;
   std::vector<Helper*> _idle;
   int _working = 0;    //!< helpers that did not break
   int _in_flight = 0;  //!< measurements talking to a helper, waited for before the helpers go away
};

#endif  // MEASURINGPROCESSES_H
