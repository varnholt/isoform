#include "editor/editorextensions.h"

#include <algorithm>

void EditorExtensions::addMenuItem(MenuItemExtension item)
{
   _menu_items.push_back(std::move(item));
}

void EditorExtensions::addPanel(PanelExtension panel)
{
   _panels.push_back(std::move(panel));
}

void EditorExtensions::addViewportTool(ViewportToolExtension tool)
{
   _viewport_tools.push_back(std::move(tool));
}

const std::vector<MenuItemExtension>& EditorExtensions::menuItems() const
{
   return _menu_items;
}

const std::vector<PanelExtension>& EditorExtensions::panels() const
{
   return _panels;
}

const std::vector<ViewportToolExtension>& EditorExtensions::viewportTools() const
{
   return _viewport_tools;
}

const ViewportToolExtension* EditorExtensions::findTool(const std::string& id) const
{
   const auto it = std::ranges::find(_viewport_tools, id, &ViewportToolExtension::id);
   return (it != _viewport_tools.end()) ? &*it : nullptr;
}
