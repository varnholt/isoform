#include "editor/editorextensions.h"

#include <algorithm>
#include <glm/vec4.hpp>

#include "editor/editoricons.h"

std::optional<glm::vec2> ViewportInput::toScreen(const glm::vec3& point) const
{
   const glm::vec4 clip = view_projection * glm::vec4(point, 1.0f);
   if (clip.w <= 0.0f)
   {
      return std::nullopt;
   }
   const glm::vec2 ndc = glm::vec2(clip) / clip.w;
   return screen_origin + glm::vec2((ndc.x + 1.0f) * 0.5f * viewport_size.x, (1.0f - ndc.y) * 0.5f * viewport_size.y);
}

void EditorExtensions::addMenuItem(MenuItemExtension item)
{
   if (item.icon.empty())
   {
      item.icon = editoricons::extension_item;
   }
   _menu_items.push_back(std::move(item));
}

void EditorExtensions::addPanel(PanelExtension panel)
{
   _panels.push_back(std::move(panel));
}

void EditorExtensions::addViewportTool(ViewportToolExtension tool)
{
   if (tool.icon.empty())
   {
      tool.icon = editoricons::viewport_tool;
   }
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
