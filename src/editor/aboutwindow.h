#ifndef ABOUTWINDOW_H
#define ABOUTWINDOW_H

#include <imgui.h>

/// \brief Help > About Isoform: what the program is, its version, licence and credits, and details for a bug report.
class AboutWindow
{
public:
   /// \brief opens the window.
   void show();

   /// \brief draws the window while it is open.
   void draw();

private:
   bool _open = false;
   ImTextureID _icon = 0;
};

#endif  // ABOUTWINDOW_H
