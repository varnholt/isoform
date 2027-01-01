#ifndef HOWTOPAGE_H
#define HOWTOPAGE_H

#include "editor/editorcontext.h"

/// \brief Help > Show me how: the tasks the guide knows, in groups. Picking one closes the page and starts the guide.
class HowToPage
{
public:
   /// \brief opens the page.
   void show();

   /// \brief draws the page while it is open; sets context.how_to_request when a task is picked.
   void draw(EditorContext& context);

private:
   bool _open_requested = false;
};

#endif  // HOWTOPAGE_H
