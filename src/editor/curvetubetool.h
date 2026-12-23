#ifndef CURVETUBETOOL_H
#define CURVETUBETOOL_H

class EditorExtensions;

/// \brief the Curve tube viewport tool, like ZBrush's CurveTube: draw a stroke on the model and a tube follows it as
/// a new Skeleton shape (core/curvetube.h).
namespace curvetubetool
{
/// \brief id of the viewport tool.
constexpr const char* tool_id = "curve_tube";

/// \brief adds the tool to the toolbar and the viewport.
void addCurveTubeTool(EditorExtensions& extensions);
}  // namespace curvetubetool

#endif  // CURVETUBETOOL_H
