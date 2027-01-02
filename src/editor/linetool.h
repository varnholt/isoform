#ifndef LINETOOL_H
#define LINETOOL_H

struct EditorContext;
struct NodeType;
class EditorExtensions;

/// \brief the viewport tool that draws a rope or chain: press where it starts, drag to where it ends. It makes one and
/// stops, so the card with the part's values can show.
namespace linetool
{
/// \brief id of the viewport tool.
constexpr const char* tool_id = "draw_line";

/// \brief lets the user draw this part next; linepart::isLine() must hold for it.
void start(EditorContext& context, const NodeType& part);

void addLineTool(EditorExtensions& extensions);
}  // namespace linetool

#endif  // LINETOOL_H
