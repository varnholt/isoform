#ifndef WIDGETS_H
#define WIDGETS_H

#include <imgui.h>
#include <glm/vec3.hpp>

#include "core/nodetype.h"
#include "core/units.h"

/// \brief small drawing helpers shared by the panels, so every field and badge looks and behaves the same.
namespace widgets
{
/// \brief returns the colour of a boolean mode: Add green, Subtract red, Intersect blue.
ImVec4 modeColor(BooleanMode mode);

/// \brief returns the name the user sees for a boolean mode ("Add", "Subtract", "Intersect").
const char* modeName(BooleanMode mode);

/// \brief draws the operation badge of an object at the cursor; the base of a group gets an empty slot.
/// \return true when clicked
bool operationBadge(const char* id, BooleanMode mode, bool is_base);

/// \brief shows a tooltip for the last item when the mouse rests on it.
void tooltip(const char* text);

/// \brief starts a property row: the label on the left, the cursor placed for a full-width field on the right.
void rowLabel(const char* label);

/// \brief draws the field for one node parameter, in the display unit for lengths and degrees for angles.
/// \return true when the value changed this frame
bool parameter(const ParameterSpec& spec, glm::vec3& value, DisplayUnit unit);

/// \brief draws a length field with up to three components; values are millimetres, shown in the display unit.
bool lengthField(const char* label, float* millimetres, int components, DisplayUnit unit, float min_mm, float max_mm);

/// \brief draws only the field of lengthField, at the current item width, e.g. in a table cell.
bool lengthValue(const char* id, float* millimetres, int components, DisplayUnit unit, float min_mm, float max_mm);

/// \brief draws a square toggle button with an icon, highlighted while active.
/// \return true when clicked
bool toolButton(const char* icon, bool active, const char* tooltip_text);

/// \brief draws a heading with a thin rule, for sections of a panel.
void sectionHeading(const char* text);
}  // namespace widgets

#endif  // WIDGETS_H
