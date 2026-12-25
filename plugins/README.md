# Compiled plugins

A compiled plugin is a shared library (`.dll` on Windows, `.so` on Linux, `.dylib` on macOS) that adds
export formats, menu commands and panels to Isoform without changing Isoform itself.

## Where they go

Isoform loads every plugin file in the `plugins` folder next to the program at start-up. The
**Plugins** panel (a tab next to the Timeline) lists them:

- the checkbox turns a plugin on or off. Off hides its menu items and panels right away and keeps it
  from loading at the next start. The choice is kept in `plugins/plugins.json`.
- a plugin that could not load shows why, for example when it was made for another interface version.
- what a plugin logs shows under its name.

The command line uses the same folder (or `--plugins <folder>`):

    isoform_cli plugins
    isoform_cli export model.isoform --format ply_points --out model.ply

The MCP server offers the same as `list_plugins` and `export_mesh`.

## Writing one

A plugin speaks the plain C interface in `src/plugins/isoform_plugin.h`, so any compiler and any
language that can call C works. Only C types cross it: numbers, UTF-8 strings and opaque handles.
It exports two functions:

    ISOFORM_PLUGIN_EXPORT uint32_t isoform_plugin_api_version(void) { return ISOFORM_PLUGIN_API_VERSION; }
    ISOFORM_PLUGIN_EXPORT int isoform_plugin_load(const IsoformHostApi* host) { ...; return 1; }

In `isoform_plugin_load` it registers what it offers through `host`:

| Call | Adds |
|---|---|
| `add_exporter` | an export format: "Export > label..." in the editor, `export --format id` on the command line. Its `write` callback gets the scene's triangle mesh (millimetres) and the file to write. |
| `add_command` | a menu item, `menu_path` like `"Tools/Count objects"`; `run` gets the scene. |
| `add_panel` | a dockable panel, placed next to the Plugins panel; `draw` gets the scene and widgets (`ui_text`, `ui_button`, `ui_checkbox`, `ui_slider_float`). |
| `log` | a message shown with the plugin in the Plugins panel. |

The scene can be read with `scene_object_count`, `scene_object_name` and `scene_selected_count`.
Strings and arrays Isoform hands over are valid only during the call.

`plugins/examples/ply_points/ply_points.c` is a complete example: a PLY point cloud exporter and a
small panel. It builds with Isoform into the editor's plugins folder. A plugin of your own builds with
CMake like this:

    add_library(my_plugin MODULE my_plugin.c)
    target_include_directories(my_plugin PRIVATE <isoform>/src/plugins)
    set_target_properties(my_plugin PROPERTIES PREFIX "")

## Compatibility

Isoform refuses a plugin whose `isoform_plugin_api_version()` differs from its own and never calls it.
The interface only grows at the end of `IsoformHostApi`; `struct_size` says how much of it the running
Isoform has. A change that breaks plugins raises the version.

Plugins run inside Isoform with full rights: only install plugins you trust.
