// The editor side of compiled plugins: their exporters and commands as menu items, their panels as
// dockable panels, and the Plugins panel that lists them and turns them on and off.
#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <memory>

#include "core/samplingregion.h"
#include "core/shadergenerator.h"
#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/filedialog.h"
#include "editor/theme.h"
#include "gpu/volumesampler.h"
#include "plugins/pluginmanager.h"
#include "plugins/pluginviews.h"

namespace
{
// Exports sample the scene on a grid this many cells along its longest side, but never finer than
// min_cell_mm. Plugins that need finer meshes can be run from isoform_cli export with --resolution.
constexpr float cells_along_longest_side = 256.0f;
constexpr float min_cell_mm = 0.05f;

struct IsoformUiTag
{
};

void uiText(IsoformUi*, const char* text)
{
   ImGui::TextWrapped("%s", (text != nullptr) ? text : "");
}

int uiButton(IsoformUi*, const char* label)
{
   return ImGui::Button((label != nullptr) ? label : "") ? 1 : 0;
}

int uiCheckbox(IsoformUi*, const char* label, int* value)
{
   bool checked = (value != nullptr) && (*value != 0);
   const bool changed = ImGui::Checkbox((label != nullptr) ? label : "", &checked);
   if (changed && (value != nullptr))
   {
      *value = checked ? 1 : 0;
   }
   return changed ? 1 : 0;
}

int uiSliderFloat(IsoformUi*, const char* label, float* value, float min, float max)
{
   return ((value != nullptr) && ImGui::SliderFloat((label != nullptr) ? label : "", value, min, max)) ? 1 : 0;
}

IsoformScene sceneOf(const EditorContext& context)
{
   return makePluginScene(context.document.scene(), static_cast<int>(context.document.selection().size()));
}

/// builds the scene's triangle mesh on the GPU, the way Export > STL does at its default quality
bool buildMesh(EditorContext& context, Mesh& mesh, std::string& error)
{
   if (context.sampler == nullptr)
   {
      error = "the GPU sampler is not available";
      return false;
   }
   const Scene& scene = context.document.scene();
   const GeneratedScene code = generateSceneCode(scene, context.library, ParameterBinding::Baked);
   const auto bounds = context.sampler->findBounds(code, surfaceSearchBox(scene), error);
   if (!bounds.has_value())
   {
      error = "the scene has no surface to export";
      return false;
   }
   const glm::vec3 size = bounds->max - bounds->min;
   const float longest = std::max({size.x, size.y, size.z});
   DistanceGrid grid = gridAround(*bounds, std::max(longest / cells_along_longest_side, min_cell_mm));
   if (!context.sampler->mesh(code, grid, mesh, error))
   {
      return false;
   }
   if (mesh.triangleCount() == 0)
   {
      error = "the shape produced no triangles";
      return false;
   }
   return true;
}

void exportWith(PluginManager& manager, const PluginExporterEntry& exporter, EditorContext& context)
{
   const std::filesystem::path& scene_path = context.document.path();
   const std::filesystem::path stem = scene_path.empty() ? std::filesystem::path("model") : scene_path.stem();
   std::wstring suggested = stem.wstring() + std::filesystem::path(exporter.extension).wstring();
   auto target = askForFileToSave(FileKind::Other, suggested);
   if (!target.has_value())
   {
      return;
   }
   if (!target->has_extension() && !exporter.extension.empty())
   {
      target->replace_extension(exporter.extension);
   }
   Mesh mesh;
   std::string error;
   if (!buildMesh(context, mesh, error) || !manager.runExporter(exporter, mesh, *target, error))
   {
      context.log.add(LogWindow::Level::Error, exporter.label + " export failed: " + error);
      context.log.show();
      return;
   }
   context.log.add(
      LogWindow::Level::Info,
      exporter.label + ": wrote " + std::to_string(mesh.positions.size()) + " points to " + target->filename().string()
   );
}

// Only what the On checkbox does not already say.
const char* statusOf(const PluginInfo& info)
{
   if (!info.error.empty())
   {
      return "did not load";
   }
   if (!info.loaded && info.enabled)
   {
      return "turns on at the next start";
   }
   return "";
}

void drawPluginsPanel(PluginManager& manager, const std::filesystem::path& folder)
{
   const auto& plugins = manager.plugins();
   if (plugins.empty())
   {
      ImGui::TextWrapped("No compiled plugins. Put plugin files (.dll, .so, .dylib) into this folder and restart Isoform:");
      ImGui::TextColored(theme::colors().text_dim, "%s", folder.string().c_str());
      return;
   }
   ImGui::TextColored(theme::colors().text_dim, "Plugin folder: %s", folder.string().c_str());
   if (!ImGui::BeginTable("plugins", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
   {
      return;
   }
   ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed);
   ImGui::TableSetupColumn("Plugin");
   ImGui::TableHeadersRow();
   for (std::size_t index = 0; index < plugins.size(); ++index)
   {
      const PluginInfo& info = plugins[index];
      ImGui::PushID(static_cast<int>(index));
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      bool enabled = info.enabled;
      if (ImGui::Checkbox("##on", &enabled))
      {
         manager.setEnabled(index, enabled);
      }
      if (ImGui::IsItemHovered())
      {
         ImGui::SetTooltip("Turn the plugin on or off; the choice is kept for the next start");
      }
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted(info.name.c_str());
      const char* status = statusOf(info);
      if (status[0] != 0)
      {
         ImGui::SameLine();
         ImGui::TextColored(info.error.empty() ? theme::colors().text_dim : theme::colors().warning, "(%s)", status);
      }
      if (!info.error.empty())
      {
         ImGui::TextColored(theme::colors().text_dim, "%s", info.error.c_str());
      }
      for (const std::string& message : info.messages)
      {
         ImGui::TextColored(theme::colors().text_dim, "%s", message.c_str());
      }
      ImGui::PopID();
   }
   ImGui::EndTable();
}
}  // namespace

void registerPluginExtensions(EditorExtensions& extensions)
{
   // the plugins stay loaded until the program ends, so the functions they registered stay valid
   static PluginManager manager;
   static IsoformUiTag ui_tag;
   auto* ui = reinterpret_cast<IsoformUi*>(&ui_tag);
   const std::filesystem::path folder = pluginFolderNextToProgram();
   manager.setUiFunctions({uiText, uiButton, uiCheckbox, uiSliderFloat});
   manager.load(folder);

   for (const PluginExporterEntry& exporter : manager.exporters())
   {
      MenuItemExtension item;
      item.menu_path = "Export/" + exporter.label + "...";
      item.icon = ICON_FA_PLUG;
      item.tooltip = "Export with the " + manager.plugins()[exporter.plugin].name + " plugin (" + exporter.extension + ")";
      item.run = [&exporter](EditorContext& context) { exportWith(manager, exporter, context); };
      item.is_enabled = [&exporter](const EditorContext&) { return manager.isActive(exporter.plugin); };
      extensions.addMenuItem(std::move(item));
   }
   for (const PluginCommandEntry& command : manager.commands())
   {
      MenuItemExtension item;
      item.menu_path = command.menu_path;
      item.icon = ICON_FA_PLUG;
      item.tooltip = command.tooltip;
      item.run = [&command](EditorContext& context)
      {
         IsoformScene scene = sceneOf(context);
         manager.runCommand(command, scene);
      };
      item.is_enabled = [&command](const EditorContext&) { return manager.isActive(command.plugin); };
      extensions.addMenuItem(std::move(item));
   }
   for (const PluginPanelEntry& panel : manager.panels())
   {
      PanelExtension extension;
      extension.title = std::string(ICON_FA_PLUG "  ") + panel.title + "###plugin_" + panel.title;
      // next to the Plugins panel, where plugin things live; not a mostly empty tab beside Properties
      extension.slot = DockSlot::Bottom;
      extension.draw = [&panel, ui](EditorContext& context)
      {
         if (!manager.isActive(panel.plugin))
         {
            ImGui::TextColored(theme::colors().text_dim, "Turned off in the Plugins panel.");
            return;
         }
         IsoformScene scene = sceneOf(context);
         manager.drawPanel(panel, ui, scene);
      };
      extensions.addPanel(std::move(extension));
   }

   PanelExtension plugins_panel;
   plugins_panel.title = ICON_FA_PLUG "  Plugins###plugins";
   plugins_panel.slot = DockSlot::Bottom;
   plugins_panel.draw = [folder](EditorContext&) { drawPluginsPanel(manager, folder); };
   extensions.addPanel(std::move(plugins_panel));
}
