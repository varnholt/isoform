#ifndef DOCUMENT_H
#define DOCUMENT_H

#include <deque>
#include <filesystem>
#include <functional>
#include <vector>

#include "core/scene.h"

/// \brief the open scene with its selection, file and undo history.
///
/// Undo keeps whole scene snapshots. Panels change the scene directly and call touch(); at the end of
/// a frame in which nothing is being dragged, the change becomes one undo step. So a long drag of a
/// field or the gizmo is a single step, and no edit can forget to record itself.
class Document
{
public:
   /// \brief returns the scene for reading or changing; call touch() after a change.
   Scene& scene();
   const Scene& scene() const;

   /// \brief marks the scene as changed.
   void touch();

   /// \brief changes what the scene shows without an undo step or an unsaved-changes mark, e.g. the animated values
   /// at another time of the timeline. The change is made to the state undo returns to as well.
   void showWithoutUndo(const std::function<void(Scene&)>& change);

   /// \brief changes the scene and every state undo and redo return to, e.g. when a node they use got other parameters.
   void changeEveryState(const std::function<void(Scene&)>& change);

   /// \brief returns a number that grows with every undo, redo, New and Open: whenever the scene was replaced by
   /// another state, whose animated values may belong to another time.
   int historyRevision() const;

   /// \brief closes a pending change into an undo step unless the user is still dragging something.
   void endFrame(bool interacting);

   /// \brief returns a number that grows with every change, undo and redo; the viewport rebuilds its shader on a new value.
   int revision() const;

   /// \brief returns a number that grows with every reset(), i.e. with every New and Open.
   int generation() const;

   /// \brief returns the selected objects; the last one is the primary selection the gizmo and Properties panel show.
   const std::vector<int>& selection() const;

   /// \brief returns the primary selected object id, or -1.
   int primary() const;

   /// \brief returns true when the object is selected.
   bool isSelected(int id) const;

   /// \brief selects one object, or nothing with -1.
   void select(int id);

   /// \brief selects every visible top-level object. Their children move with them, so they are not added
   /// separately (a child selected next to its group would move twice).
   void selectAll();

   /// \brief selects the visible objects that are not selected and hold nothing selected, and drops the rest. When
   /// everything selected sits in one group, that group's parts are inverted; otherwise the top-level objects.
   void invertSelection();

   /// \brief adds an object to the selection or removes it.
   void toggleSelected(int id);

   /// \brief drops selected ids that no longer exist.
   void validateSelection();

   bool canUndo() const;
   bool canRedo() const;
   void undo();
   void redo();

   /// \brief replaces the scene, e.g. after New or Open, and clears the history.
   void reset(const Scene& scene, const std::filesystem::path& path);

   /// \brief throws away the edit in progress, e.g. a drag creation cancelled with Esc, leaving no undo step.
   void cancelPending();

   /// \brief returns the file the scene was loaded from or saved to; empty for a new scene.
   const std::filesystem::path& path() const;

   /// \brief records a successful save.
   void markSaved(const std::filesystem::path& path);

   /// \brief returns true when there are changes since the last save.
   bool isModified() const;

private:
   /// \brief true when the object or anything inside it is selected.
   bool holdsSelection(const SceneObject& object) const;

   /// \brief returns the group every selected object sits in directly, or the scene's root when they sit in different
   /// groups or nothing is selected.
   const SceneObject& selectionGroup() const;

   struct State
   {
      Scene scene;
      std::vector<int> selection;
      int stamp = 0;  //!< unique per edit, so undoing back to the saved state counts as unmodified
   };

   void commitPending();

   State _current;
   State _committed;  //!< the state the next undo step returns to
   bool _pending = false;
   std::deque<State> _undo;
   std::vector<State> _redo;
   int _revision = 0;
   int _history_revision = 0;
   int _generation = 0;
   int _next_stamp = 0;
   int _saved_stamp = 0;
   std::filesystem::path _path;
};

#endif  // DOCUMENT_H
