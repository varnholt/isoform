#ifndef FINDER_H
#define FINDER_H

#include <functional>
#include <string>
#include <vector>

#include "editor/editorcontext.h"

/// \brief the Find box: type what you want to do, and it runs any command, tool, shape, modifier or material.
///
/// Every line says where the thing lives, so the next time it is found without searching.
class Finder
{
public:
   /// \brief opens the box with an empty search.
   void show();

   /// \brief draws the box while it is open.
   void draw(EditorContext& context);

private:
   struct Entry
   {
      std::string name;
      std::string icon;
      std::string place;     //!< where it lives, e.g. "View menu"
      std::string keywords;  //!< other words it is found by
      std::string shortcut;
      bool enabled = true;
      std::function<void(EditorContext&)> run;
   };

   static std::vector<Entry> collect(const EditorContext& context);
   std::vector<Entry> matches(const EditorContext& context) const;

   bool _open_requested = false;
   std::string _search;
   int _picked = 0;
};

#endif  // FINDER_H
