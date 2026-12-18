#pragma once

#include <imgui.h>

#include <string>

struct NodeType;

/// \brief the small icons shown next to modifiers in the editor's lists.
namespace modifiericons
{
/// \brief returns the icon glyph for a built-in icon name (a node's @icon); unknown or empty names get the generic one.
const char* glyph(const std::string& icon_name);

/// \brief returns the icon glyph of a modifier type; nullptr (a type missing from the library) gets the generic one.
const char* glyphOf(const NodeType* type);

/// \brief draws the icon centred in a fixed-width cell at the cursor, so the names after it line up.
void drawIcon(const char* glyph, const ImVec4& color);

/// \brief a list entry with the type's icon and name; returns true when clicked.
bool selectable(const NodeType& type);
}  // namespace modifiericons
