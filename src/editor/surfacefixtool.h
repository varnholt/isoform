#ifndef SURFACEFIXTOOL_H
#define SURFACEFIXTOOL_H

class EditorExtensions;

/// \brief the Fix surface tool: sets how a part's rows lie by working on the model itself, no UV editor. A click on a
/// part starts its rows at the end nearest the click, a drag across it says which way the rows go, and dragging its
/// seam line turns the seam out of sight. The fixes are kept on the part's Surface Map (SurfacePartFix).
namespace surfacefixtool
{
void addSurfaceFixTool(EditorExtensions& extensions);
}  // namespace surfacefixtool

#endif  // SURFACEFIXTOOL_H
