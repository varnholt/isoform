#ifndef USERPARTDIALOG_H
#define USERPARTDIALOG_H

#include <string>

#include "editor/editorcontext.h"

/// \brief asks for the name of a part of one's own, or whether to replace or delete one, and does it. Opened by
/// EditorContext::part_request.
class UserPartDialog
{
public:
   /// \brief draws the open question, if any; call once per frame.
   void draw(EditorContext& context);

private:
   std::string run(EditorContext& context, const PartRequest& request);

   std::string _name;
   std::string _problem;  //!< why the last try failed
};

#endif  // USERPARTDIALOG_H
