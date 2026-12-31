#ifndef EDITOREXTENSIONS_H
#define EDITOREXTENSIONS_H

#include <functional>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <vector>

struct EditorContext;
struct ImDrawList;

/// \brief where an extension panel docks by default.
enum class DockSlot
{
   Left,
   Right,
   Bottom,
   Center,  //!< a tab next to the viewport
};

/// \brief a menu entry. Those of the Tools and Export menus also show in the toolbar's lists of the same name.
struct MenuItemExtension
{
   std::string menu_path;  //!< top-level menu and label, e.g. "Export/glTF with textures..."
   std::string icon;       //!< Font Awesome glyph (IconsFontAwesome6.h); empty gets a generic puzzle piece
   std::string shortcut;   //!< shown next to the item and in tooltips, e.g. "Ctrl+B"; the extension handles the key itself
   std::string tooltip;
   std::function<void(EditorContext&)> run;
   std::function<bool(const EditorContext&)> is_enabled;  //!< may be empty: always enabled
};

/// \brief a dockable panel.
struct PanelExtension
{
   std::string title;  //!< window title, unique; include an icon and a ### id
   DockSlot slot = DockSlot::Right;
   bool open_by_default = true;
   std::function<void(EditorContext&)> draw;  //!< called inside ImGui::Begin/End of the panel
};

/// \brief what a viewport tool sees of the mouse in one frame.
struct ViewportInput
{
   glm::vec2 mouse{0.0f};  //!< viewport pixels, origin top left
   glm::vec2 viewport_size{0.0f};
   glm::vec2 screen_origin{0.0f};  //!< screen position of the viewport's top left corner, for drawing overlays
   glm::vec3 ray_origin{0.0f};     //!< world space, millimetres
   glm::vec3 ray_direction{0.0f};
   bool hovered = false;  //!< the mouse is over the viewport image
   bool left_clicked = false;
   bool left_down = false;
   bool left_released = false;
   bool shift = false;
   bool ctrl = false;
   bool alt = false;
   float wheel = 0.0f;
   glm::mat4 view_projection{1.0f};
   std::function<std::optional<glm::vec3>(glm::vec2)> surface_at;  //!< world position of the surface under a pixel
   std::function<int(glm::vec2)> object_at;                        //!< object id under a pixel, -1 for none

   /// \brief returns the screen position of a world point, for drawing overlays; nothing when it is behind the camera.
   std::optional<glm::vec2> toScreen(const glm::vec3& point) const;
};

/// \brief a tool that takes over the left mouse button in the viewport (create by dragging, measure, sculpt ...).
/// Camera navigation (Alt / middle mouse) keeps working while a tool is active.
struct ViewportToolExtension
{
   std::string id;  //!< unique, e.g. "measure"
   std::string name;
   std::string icon;  //!< Font Awesome glyph; empty gets a generic magic wand
   std::string shortcut;
   std::string tooltip;
   bool show_in_toolbar = false;   //!< a button of its own; the others are in the toolbar's Tools list
   bool started_by_panel = false;  //!< a panel starts it for the shapes it fits, so no menu or list offers it
   bool owns_delete_key = false;   //!< while active, Delete goes to the tool instead of deleting the selected objects
   /// \brief handles one frame of input while the tool is active; returns false when the tool finished and the
   /// viewport should go back to the previous tool.
   std::function<bool(EditorContext&, const ViewportInput&)> update;
   /// \brief draws overlays (lines, labels) over the viewport image; may be empty.
   std::function<void(EditorContext&, const ViewportInput&, ImDrawList&)> draw_overlay;
   /// \brief draws the tool's options into the Properties panel while it is active; may be empty.
   std::function<void(EditorContext&)> draw_options;
};

/// \brief everything modules and plugins add to the editor. The editor draws these alongside its own panels,
/// menus and tools.
class EditorExtensions
{
public:
   /// \brief adds a menu item (and toolbar button when asked).
   void addMenuItem(MenuItemExtension item);

   /// \brief adds a dockable panel.
   void addPanel(PanelExtension panel);

   /// \brief adds a viewport tool.
   void addViewportTool(ViewportToolExtension tool);

   const std::vector<MenuItemExtension>& menuItems() const;
   const std::vector<PanelExtension>& panels() const;
   const std::vector<ViewportToolExtension>& viewportTools() const;

   /// \brief returns the tool with this id, or nullptr.
   const ViewportToolExtension* findTool(const std::string& id) const;

private:
   std::vector<MenuItemExtension> _menu_items;
   std::vector<PanelExtension> _panels;
   std::vector<ViewportToolExtension> _viewport_tools;
};

/// \brief the id of the voxel module's sculpt tool, so other panels can start it
constexpr const char* sculpt_tool_id = "sculpt";

/// \brief registration entry points of the modules; the editor calls each once at start-up.
void registerModelingExtensions(EditorExtensions& extensions);  //!< drag creation, measure (editor work)
void registerAssetExtensions(EditorExtensions& extensions);     //!< mesh, UV, bake, paint, asset export
void registerVoxelExtensions(EditorExtensions& extensions);     //!< bake to voxels, sculpt brushes
void registerPluginExtensions(EditorExtensions& extensions);    //!< compiled plugins from the plugins folder

#endif  // EDITOREXTENSIONS_H
