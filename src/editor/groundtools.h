#ifndef GROUNDTOOLS_H
#define GROUNDTOOLS_H

struct EditorContext;
class EditorExtensions;

/// \brief putting things on the ground without typing heights (gpu/placement.h): the Drop to ground command and the
/// Scatter tool.
namespace groundtools
{
/// \brief id of the Scatter viewport tool.
constexpr const char* scatter_tool_id = "scatter";

/// \brief true when something selected can be dropped.
bool canDrop(const EditorContext& context);

/// \brief lets the selected objects fall until they touch what lies below them, EditorContext::drop_sink_mm deep.
void dropSelection(EditorContext& context);

/// \brief adds the menu item, its toolbar button and the tool.
void addGroundTools(EditorExtensions& extensions);
}  // namespace groundtools

#endif  // GROUNDTOOLS_H
