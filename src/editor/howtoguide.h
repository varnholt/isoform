#ifndef HOWTOGUIDE_H
#define HOWTOGUIDE_H

#include <cstddef>
#include <vector>

#include "editor/howto.h"

/// \brief a small card that walks through one task in the open scene, step by step.
///
/// It outlines the control each step needs and goes on once the step is done. It is gone after the last one.
class HowToGuide
{
public:
   /// \brief starts a task; one that was running ends.
   void start(const EditorContext& context, const OrbitCamera& camera, const howto::Task& task);

   /// \brief tells that an export dialog opened.
   void exportOpened();

   /// \brief draws the card over the lower part of the viewport.
   /// \return the titles of the panels to bring to the front for a step that just began
   std::vector<const char*> draw(EditorContext& context, const OrbitCamera& camera);

private:
   void enter(const EditorContext& context, const OrbitCamera& camera, std::size_t step);
   void stop();
   bool isStepDone(const EditorContext& context, const OrbitCamera& camera) const;

   const howto::Task* _task = nullptr;
   std::vector<const howto::Step*> _steps;  //!< those of the task that are needed
   std::size_t _step = 0;
   bool _export_opened = false;
   bool _entered = false;
   bool _place_card = false;  //!< the card goes to the place of the step; otherwise it stays where the user dragged it
   int _settling_frames = 0;  //!< frames left in which the card takes the height of the new step's text
   float _card_left = 0.0f;   //!< where the card was before the step changed
   float _card_bottom = 0.0f;
   howto::Start _task_start;
   howto::Start _step_start;
   BooleanMode _mode_before = BooleanMode::Union;  //!< what new shapes did before the task, set back after it
};

#endif  // HOWTOGUIDE_H
