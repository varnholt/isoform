#ifndef WIDGETS_H
#define WIDGETS_H

#include <imgui.h>
#include <glm/vec3.hpp>

#include <cfloat>
#include <optional>
#include <string>

#include "core/nodetype.h"
#include "core/units.h"

/// \brief small drawing helpers shared by the panels, so every field and badge looks and behaves the same.
namespace widgets
{
/// \brief returns the colour of a boolean mode: Add green, Subtract red, Intersect blue.
ImVec4 modeColor(BooleanMode mode);

constexpr float tile_rounding = 6.0f;

/// \brief returns how many tiles of at least this width, in unscaled pixels, stand side by side.
int tileColumns(float available, float tile_size);

/// \brief returns the width tileSizeSlider takes.
float tileSizeSliderWidth();

/// \brief draws the slider for the size of a panel's tiles.
void tileSizeSlider(float& size, float smallest, float largest);

/// \brief changes the size of the tiles with Ctrl+mouse wheel over the current window.
void tileSizeWheel(float& size, float smallest, float largest);

/// \brief returns the flags that keep Ctrl+mouse wheel from scrolling a window that uses tileSizeWheel.
ImGuiWindowFlags tileWindowFlags();

/// \brief draws the row with the size slider that the Create and Materials panels share, and handles Ctrl+mouse wheel.
void tileSizeRow(float& size);

/// \brief returns whether a tile of this width, in real pixels, has room for a name below its picture.
bool tileShowsName(float width);

/// \brief returns the name the user sees for a boolean mode ("Add", "Subtract", "Intersect").
const char* modeName(BooleanMode mode);

/// \brief draws the operation badge of an object at the cursor. The base of a group gets an anchor that
/// cannot be clicked: it has nothing to combine with.
/// \return true when a mode badge was clicked
bool operationBadge(const char* id, BooleanMode mode, bool is_base);

/// \brief draws a button for a boolean mode: its badge and name, tinted in the mode colour while active.
/// Used wherever a mode is picked, so Add, Subtract and Intersect look the same in every panel.
/// \param width the button width, or 0 to fit the badge and name
/// \return true when clicked
bool modeButton(BooleanMode mode, bool active, float width);

/// \brief draws Add, Subtract and Intersect as one row of equal buttons. When the panel is too narrow for their
/// names, each button takes the width of its name and the row wraps, so no name is ever cut off.
/// \return the mode that was clicked, if any
std::optional<BooleanMode> modeButtonRow(BooleanMode active, const std::string& guide_prefix = "");

/// \brief keeps the next item on this line when its width fits, and starts a new line when it does not, so rows of
/// controls wrap in a narrow panel or at a large interface size instead of running past the edge.
void sameLineIfFits(float next_width, float spacing = -1.0f);

/// \brief returns the width ImGui::Button gives this label.
float buttonWidth(const char* label);

/// \brief makes the current window, when it is docked above or below the viewport, tall enough for its contents.
/// For strips of controls like the timeline, whose rows wrap at large interface sizes and must not be cut off.
void growDockedWindowToFitContents();

/// \brief shows a tooltip for the last item when the mouse rests on it; over a field's step arrows these explain
/// themselves instead.
void tooltip(const char* text);

/// \brief sets the snap steps that the arrows of length and angle fields use; call once per frame.
void setStepSnap(const StepSnap& snap);

/// \brief returns the snap steps set with setStepSnap.
const StepSnap& stepSnap();

/// \brief how a number field shows and changes its values; min, max, speed and step are in the shown unit.
struct NumberSpec
{
   const char* format = "%.3f";
   const char* narrow_format = nullptr;  //!< used where the value does not fit in format, e.g. without its unit
   float speed = 0.01f;                  //!< change per pixel of mouse drag
   float step = 0.1f;                    //!< change per click of the arrows; Shift ten times, Ctrl a tenth
   float min_value = -FLT_MAX;
   float max_value = FLT_MAX;
   bool slider = false;              //!< a slider over min..max instead of a drag field
   const char* zero_name = nullptr;  //!< shown instead of a value of 0; without a percent sign
};

/// \brief draws up to three number fields at the current item width, each with small up and down arrows at its right
/// edge: a click steps the value, holding repeats. Values are clamped to the range.
/// \return true when a value changed this frame
bool numberValue(const char* id, float* values, int components, const NumberSpec& spec);

/// \brief starts a property row: the label on the left, the cursor placed for a full-width field on the right.
void rowLabel(const char* label);

/// \brief draws the field for one node parameter, in the display unit for lengths and degrees for angles.
/// \return true when the value changed this frame
bool parameter(const ParameterSpec& spec, glm::vec3& value, DisplayUnit unit);

/// \brief draws the field for a text parameter: a box for the text, several lines allowed.
/// \return true when the text changed this frame
bool textParameter(const ParameterSpec& spec, std::string& text);

/// \brief draws a length field with up to three components; values are millimetres, shown in the display unit.
/// The arrows step by step_mm, or with 0 by the grid snap (1 mm without snapping).
bool lengthField(
   const char* label,
   float* millimetres,
   int components,
   DisplayUnit unit,
   float min_mm,
   float max_mm,
   float step_mm = 0.0f,
   const char* zero_name = nullptr
);

/// \brief draws only the field of lengthField, at the current item width, e.g. in a table cell.
bool lengthValue(
   const char* id,
   float* millimetres,
   int components,
   DisplayUnit unit,
   float min_mm,
   float max_mm,
   float step_mm = 0.0f,
   const char* zero_name = nullptr
);

/// \brief draws a square toggle button with an icon, highlighted while active.
/// \return true when clicked
bool toolButton(const char* icon, bool active, const char* tooltip_text);

/// \brief draws a toggle button with an icon and its name, highlighted while active; an empty name leaves the icon.
/// \return true when clicked
bool labelledToolButton(const char* icon, const char* name, bool active);

/// \brief draws dimmed text on the rest of the line, ending in "..." when it does not fit; the full text is then shown
/// in a tooltip. For status lines next to controls, which must not run past the panel edge.
void fittedText(const std::string& text);

/// \brief places the next window like every dialog: centred on the main window, at the given size in unscaled pixels.
/// Only the first time it opens; after that it stays where the user put it.
void placeDialog(float width, float height);

/// \brief draws a heading with a thin rule, for sections of a panel.
void sectionHeading(const char* text);
}  // namespace widgets

#endif  // WIDGETS_H
