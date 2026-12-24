#ifndef CURVEREPEATTOOL_H
#define CURVEREPEATTOOL_H

class EditorExtensions;

/// \brief the Repeat along curve viewport tool, like ZBrush's Insert Multi Mesh curve: draw a stroke on the model and
/// copies of the selected part line up along it, standing on the surface (core/curverepeat.h).
namespace curverepeattool
{
/// \brief id of the viewport tool.
constexpr const char* tool_id = "repeat_along_curve";

/// \brief adds the tool to the toolbar and the viewport.
void addCurveRepeatTool(EditorExtensions& extensions);
}  // namespace curverepeattool

#endif  // CURVEREPEATTOOL_H
