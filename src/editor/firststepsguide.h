#ifndef FIRSTSTEPSGUIDE_H
#define FIRSTSTEPSGUIDE_H

#include <cstddef>

#include "core/scene.h"
#include "editor/editorcontext.h"

/// \brief Help > First steps: a card that walks a newcomer through a first model, one small task at a time.
///
/// It outlines the control each task needs and goes on by itself once the task is done (core/firststeps.h).
class FirstStepsGuide
{
public:
   /// \brief starts with the first task, from the scene as it is.
   void start(EditorContext& context);

   /// \brief tells that an export dialog opened, which is the last task.
   void exportOpened();

   /// \brief draws the card over the lower part of the viewport.
   /// \return the title of the panel the task that just began needs in front, or nullptr
   const char* draw(EditorContext& context);

private:
   void enter(EditorContext& context, std::size_t step);
   void stop();

   bool _active = false;
   std::size_t _step = 0;
   bool _exported = false;
   bool _entered = false;
   Scene _before;  //!< the scene when the task began
};

#endif  // FIRSTSTEPSGUIDE_H
