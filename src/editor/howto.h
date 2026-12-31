#ifndef HOWTO_H
#define HOWTO_H

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/scene.h"
#include "editor/editorcontext.h"
#include "editor/orbitcamera.h"

/// \brief the tasks the guide can walk through, and how it notices that a step was done.
namespace howto
{
/// \brief how things were when a step or a task began.
struct Start
{
   Scene scene;
   OrbitCamera camera;
   std::size_t own_materials = 0;
};

/// \brief how things are now.
struct Now
{
   const EditorContext& context;
   const OrbitCamera& camera;
   bool export_opened = false;
};

struct Step
{
   /// \brief when the guide leaves the step.
   enum class Leaves
   {
      WhenDone,
      WhenAsked,  //!< the user tries until it looks right, then presses Next
   };

   /// \brief where the card goes, so it does not cover what the step is about.
   enum class CardPlace
   {
      Bottom,
      TopRight,
   };

   std::string title;
   std::string text;
   CardPlace card_place = CardPlace::Bottom;
   std::vector<const char*> panels;  //!< brought to the front when the step begins
   std::vector<std::string> marks;   //!< the controls to outline, see guidemarks
   std::function<bool(const Start&, const Now&)> done;
   Leaves leaves = Leaves::WhenDone;
   bool since_task_began = false;  //!< done compares with the start of the task, so an earlier step may do this one too
   std::function<bool(const EditorContext&)> needless;  //!< left out when this is true as the task begins
};

struct Task
{
   std::string id;
   std::string group;
   std::string name;
   std::string about;
   std::string icon;
   std::string keywords;
   std::vector<Step> steps;
};

/// \brief the task that starts with a new, empty scene; all others work in the open one.
constexpr const char* first_model = "first_model";

/// \brief every task, those of one group next to each other.
const std::vector<Task>& tasks();

/// \brief returns the task with that id, or nullptr.
const Task* find(std::string_view id);

/// \brief notes how things are now.
Start startOf(const EditorContext& context, const OrbitCamera& camera);
}  // namespace howto

#endif  // HOWTO_H
