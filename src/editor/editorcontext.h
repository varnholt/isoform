#ifndef EDITORCONTEXT_H
#define EDITORCONTEXT_H

#include <IconsFontAwesome6.h>

#include <functional>
#include <glm/vec3.hpp>
#include <string>

#include "core/nodelibrary.h"
#include "editor/commands.h"
#include "editor/document.h"
#include "editor/logwindow.h"
#include "editor/settings.h"

/// \brief window titles of the docked panels; the dock layout places windows by these names.
namespace panel_names
{
constexpr const char* create = ICON_FA_SHAPES "  Create###create";
constexpr const char* scene = ICON_FA_LIST "  Scene###scene";
constexpr const char* modify = ICON_FA_SLIDERS "  Modify###modify";
constexpr const char* viewport = ICON_FA_CUBE "  Viewport###viewport";
}  // namespace panel_names

/// \brief the transform tool, as in 3ds Max: Q select, W move, E rotate, R scale.
enum class Tool
{
   Select,
   Move,
   Rotate,
   Scale,
};

/// \brief what every panel works with; owned by the editor.
struct EditorContext
{
   Document& document;
   const NodeLibrary& library;
   Settings& settings;
   CommandQueue& commands;
   LogWindow& log;
   Tool tool = Tool::Move;
   std::string hint;                        //!< status bar text for what is under the mouse, cleared every frame
   std::function<glm::vec3()> focus_point;  //!< where new objects appear: the surface at the view centre or the camera target
};

#endif  // EDITORCONTEXT_H
