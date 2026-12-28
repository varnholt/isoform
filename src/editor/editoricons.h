#ifndef EDITORICONS_H
#define EDITORICONS_H

#include <IconsFontAwesome6.h>

#include <string>
#include <string_view>

/// \brief the icons of editor items that are not commands, in one place, so an item shows the same icon in the menu,
/// the toolbar and the panels. Commands keep theirs in commands.cpp.
namespace editoricons
{
constexpr const char* open_recent = ICON_FA_CLOCK_ROTATE_LEFT;
constexpr const char* open_example = ICON_FA_BOOK_OPEN;
constexpr const char* scene_file = ICON_FA_FILE_LINES;
constexpr const char* group = ICON_FA_FOLDER;
constexpr const char* image_references = ICON_FA_IMAGE;
constexpr const char* viewport_layout = ICON_FA_BORDER_ALL;
constexpr const char* single_view = ICON_FA_WINDOW_MAXIMIZE;
constexpr const char* two_views = ICON_FA_TABLE_COLUMNS;
constexpr const char* four_views = ICON_FA_TABLE_CELLS_LARGE;
constexpr const char* units = ICON_FA_RULER_HORIZONTAL;
constexpr const char* appearance = ICON_FA_PALETTE;
constexpr const char* theme_dark = ICON_FA_MOON;
constexpr const char* theme_light = ICON_FA_SUN;
constexpr const char* theme_follow_system = ICON_FA_CIRCLE_HALF_STROKE;
constexpr const char* interface_size = ICON_FA_TEXT_HEIGHT;
constexpr const char* accent_color = ICON_FA_CIRCLE;  //!< drawn in the accent colour it stands for
constexpr const char* collapse_left = ICON_FA_ANGLES_LEFT;
constexpr const char* collapse_right = ICON_FA_ANGLES_RIGHT;
constexpr const char* retopology = ICON_FA_VECTOR_SQUARE;
constexpr const char* pan_view = ICON_FA_UP_DOWN_LEFT_RIGHT;
constexpr const char* online_manual = ICON_FA_BOOK;
constexpr const char* browser_version = ICON_FA_GLOBE;
constexpr const char* extension_item = ICON_FA_PUZZLE_PIECE;        //!< a module's menu item that brings no icon
constexpr const char* viewport_tool = ICON_FA_WAND_MAGIC_SPARKLES;  //!< a module's viewport tool that brings no icon

/// \brief returns the icon of a primitive type or an assembly; user nodes and unknown ids get a generic shape icon.
const char* primitive(const std::string& type_id);

/// \brief returns the icon of a group of primitives in the Create menu, such as "Standard Primitives".
const char* category(const std::string& category);

/// \brief returns how a group of primitives is titled in the Create panel and menu: in sentence case, like every
/// other label. The node files keep their category names ("Standard Primitives"), which the scene code relies on.
std::string categoryTitle(const std::string& category);

/// \brief returns an icon and a name joined the way menus show them.
std::string label(const char* icon, std::string_view name);
}  // namespace editoricons

#endif  // EDITORICONS_H
