#include "editor/document.h"

#include <algorithm>

namespace
{
// Snapshots are whole scenes; this keeps the history's memory bounded for large scenes.
constexpr std::size_t max_undo_steps = 200;
}  // namespace

Scene& Document::scene()
{
   return _current.scene;
}

const Scene& Document::scene() const
{
   return _current.scene;
}

void Document::touch()
{
   if (!_pending)
   {
      // Undo returns to the selection the edit started with, not to whatever was selected at the previous step.
      _committed.selection = _current.selection;
      _current.stamp = ++_next_stamp;
      _pending = true;
   }
   ++_revision;
}

void Document::endFrame(bool interacting)
{
   if (_pending && !interacting)
   {
      commitPending();
   }
}

void Document::commitPending()
{
   if (!_pending)
   {
      return;
   }
   _undo.push_back(std::move(_committed));
   if (_undo.size() > max_undo_steps)
   {
      _undo.pop_front();
   }
   _redo.clear();
   _committed = _current;
   _pending = false;
}

void Document::cancelPending()
{
   if (!_pending)
   {
      return;
   }
   _current = _committed;
   _pending = false;
   validateSelection();
   ++_revision;
}

void Document::showWithoutUndo(const std::function<void(Scene&)>& change)
{
   change(_current.scene);
   change(_committed.scene);
   ++_revision;
}

void Document::changeEveryState(const std::function<void(Scene&)>& change)
{
   showWithoutUndo(change);
   for (auto& state : _undo)
   {
      change(state.scene);
   }
   for (auto& state : _redo)
   {
      change(state.scene);
   }
}

int Document::historyRevision() const
{
   return _history_revision;
}

int Document::revision() const
{
   return _revision;
}

const std::vector<int>& Document::selection() const
{
   return _current.selection;
}

int Document::primary() const
{
   return _current.selection.empty() ? -1 : _current.selection.back();
}

bool Document::isSelected(int id) const
{
   return std::ranges::find(_current.selection, id) != _current.selection.end();
}

void Document::select(int id)
{
   _current.selection.clear();
   if (id > 0)
   {
      _current.selection.push_back(id);
   }
}

void Document::selectAll()
{
   _current.selection.clear();
   for (const SceneObject& object : _current.scene.root().children)
   {
      if (object.visible)
      {
         _current.selection.push_back(object.id);
      }
   }
}

void Document::invertSelection()
{
   std::vector<int> inverted;
   for (const SceneObject& object : selectionGroup().children)
   {
      if (object.visible && !holdsSelection(object))
      {
         inverted.push_back(object.id);
      }
   }
   _current.selection = std::move(inverted);
}

const SceneObject& Document::selectionGroup() const
{
   const SceneObject& root = _current.scene.root();
   const SceneObject* group = nullptr;
   for (const int id : _current.selection)
   {
      const std::vector<const SceneObject*> path = _current.scene.pathTo(id);
      if (path.size() < 2)
      {
         return root;
      }
      const SceneObject* parent = path[path.size() - 2];
      if ((group != nullptr) && (group != parent))
      {
         return root;
      }
      group = parent;
   }
   return (group != nullptr) ? *group : root;
}

bool Document::holdsSelection(const SceneObject& object) const
{
   return isSelected(object.id) || std::ranges::any_of(object.children, [this](const SceneObject& child) { return holdsSelection(child); });
}

void Document::toggleSelected(int id)
{
   if (isSelected(id))
   {
      std::erase(_current.selection, id);
   }
   else if (id > 0)
   {
      _current.selection.push_back(id);
   }
}

void Document::validateSelection()
{
   std::erase_if(_current.selection, [this](int id) { return _current.scene.find(id) == nullptr; });
}

bool Document::canUndo() const
{
   return _pending || !_undo.empty();
}

bool Document::canRedo() const
{
   return !_pending && !_redo.empty();
}

void Document::undo()
{
   commitPending();
   if (_undo.empty())
   {
      return;
   }
   _redo.push_back(std::move(_current));
   _current = std::move(_undo.back());
   _undo.pop_back();
   _committed = _current;
   validateSelection();
   ++_revision;
   ++_history_revision;
}

void Document::redo()
{
   if (_pending || _redo.empty())
   {
      return;
   }
   _undo.push_back(std::move(_current));
   _current = std::move(_redo.back());
   _redo.pop_back();
   _committed = _current;
   validateSelection();
   ++_revision;
   ++_history_revision;
}

void Document::reset(const Scene& scene, const std::filesystem::path& path)
{
   _current = State{scene, {}, ++_next_stamp};
   _committed = _current;
   _pending = false;
   _undo.clear();
   _redo.clear();
   _path = path;
   ++_revision;
   ++_history_revision;
   ++_generation;
   _saved_stamp = _current.stamp;
}

int Document::generation() const
{
   return _generation;
}

const std::filesystem::path& Document::path() const
{
   return _path;
}

void Document::markSaved(const std::filesystem::path& path)
{
   commitPending();
   _path = path;
   _saved_stamp = _current.stamp;
}

bool Document::isModified() const
{
   return _current.stamp != _saved_stamp;
}
