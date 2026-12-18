#ifndef SNAPSHOT_H
#define SNAPSHOT_H

#include <filesystem>
#include <vector>

#include "editor/commands.h"

/// \brief a developer aid that checks the look of the editor without a person at the screen.
///
///   ISOFORM_SNAPSHOT=<file.bmp>        saves the window after a few frames and quits
///   ISOFORM_SNAPSHOT_COMMANDS=<names>  comma-separated commands run first: stl, shadertoy, shortcuts,
///                                      top, front, left, perspective, zoom, rotate, scale, maximize
///   ISOFORM_SNAPSHOT_SELECT=<id>       selects an object first
class Snapshot
{
public:
   /// \brief reads the environment.
   Snapshot();

   /// \brief returns true when a snapshot was asked for.
   bool isActive() const;

   /// \brief returns the commands to run once the editor is up.
   const std::vector<Command>& commands() const;

   /// \brief returns the object id to select, or -1.
   int selection() const;

   /// \brief counts a finished frame; saves the picture when it is time.
   /// \return true when the program should quit
   bool frameDone(int framebuffer_width, int framebuffer_height);

private:
   std::filesystem::path _path;
   std::vector<Command> _commands;
   int _selection = -1;
   int _frames = 0;
};

#endif  // SNAPSHOT_H
