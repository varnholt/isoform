#ifndef GUIDEMARKS_H
#define GUIDEMARKS_H

#include <imgui.h>

#include <string>
#include <string_view>
#include <vector>

/// \brief outlines the controls the guide talks about, wherever they are drawn.
///
/// The guide names the controls it wants; a panel offers its controls by name while it draws them.
namespace guidemarks
{
/// \brief sets the names to outline from now on; none ends it.
void want(std::vector<std::string> names);

/// \brief outlines the control drawn last when it goes by a wanted name.
void item(std::string_view name);

/// \brief scrolls to the control drawn last, once, when it goes by a wanted name.
void reveal(std::string_view name);

/// \brief outlines an area of the current window, in screen pixels, when it goes by a wanted name.
void area(std::string_view name, const ImVec2& min, const ImVec2& max);

/// \brief outlines the current window, over its content drawn so far, when it goes by a wanted name.
void window(std::string_view name);
}  // namespace guidemarks

#endif  // GUIDEMARKS_H
