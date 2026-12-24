#ifndef PLUGINMANAGER_H
#define PLUGINMANAGER_H

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "plugins/isoform_plugin.h"
#include "plugins/sharedlibrary.h"

struct Mesh;

/// \brief one plugin file found in the plugins folder.
struct PluginInfo
{
   std::string name;  //!< the file name without extension; the key of the saved on/off state
   std::filesystem::path path;
   bool enabled = true;  //!< the user's choice, saved in plugins.json
   bool loaded = false;  //!< loaded at start-up and registered its features
   std::string error;    //!< why it did not load
   std::vector<std::string> messages;
};

/// \brief what plugins register, each tagged with the index of its plugin.
struct PluginExporterEntry
{
   std::size_t plugin = 0;
   std::string id;
   std::string label;
   std::string extension;
   void* user_data = nullptr;
   int (*write)(void*, IsoformExportJob*) = nullptr;
};

struct PluginCommandEntry
{
   std::size_t plugin = 0;
   std::string menu_path;
   std::string tooltip;
   void* user_data = nullptr;
   void (*run)(void*, IsoformScene*) = nullptr;
};

struct PluginPanelEntry
{
   std::size_t plugin = 0;
   std::string title;
   void* user_data = nullptr;
   void (*draw)(void*, IsoformUi*, IsoformScene*) = nullptr;
};

/// \brief the panel widgets a host offers plugins; the editor fills them with ImGui calls.
struct PluginUiFunctions
{
   void (*text)(IsoformUi*, const char*) = nullptr;
   int (*button)(IsoformUi*, const char*) = nullptr;
   int (*checkbox)(IsoformUi*, const char*, int*) = nullptr;
   int (*slider_float)(IsoformUi*, const char*, float*, float, float) = nullptr;
};

/// \brief finds, loads and keeps the compiled plugins of one folder and what they register.
///
/// Plugins stay loaded until the program ends: turning one off hides its features at once and keeps
/// it from loading at the next start.
class PluginManager
{
public:
   PluginManager();
   PluginManager(const PluginManager&) = delete;
   PluginManager& operator=(const PluginManager&) = delete;

   /// \brief sets the panel widgets; call before load().
   void setUiFunctions(const PluginUiFunctions& ui);

   /// \brief reads the saved on/off state and loads every plugin of the folder that is on.
   void load(const std::filesystem::path& folder);

   const std::vector<PluginInfo>& plugins() const;
   const std::vector<PluginExporterEntry>& exporters() const;
   const std::vector<PluginCommandEntry>& commands() const;
   const std::vector<PluginPanelEntry>& panels() const;

   /// \brief true when the plugin is loaded and on.
   bool isActive(std::size_t plugin) const;

   /// \brief turns a plugin on or off and saves the choice in the folder's plugins.json.
   void setEnabled(std::size_t plugin, bool enabled);

   /// \brief returns the active exporter with this id, or nullptr.
   const PluginExporterEntry* findExporter(const std::string& id) const;

   /// \brief has the exporter write the mesh to the file; false with the plugin's reason in error.
   bool runExporter(const PluginExporterEntry& exporter, const Mesh& mesh, const std::filesystem::path& file, std::string& error);

   /// \brief runs a command; what the plugin logs goes to its messages.
   void runCommand(const PluginCommandEntry& command, IsoformScene& scene);

   /// \brief draws a panel's contents with the host's widgets.
   void drawPanel(const PluginPanelEntry& panel, IsoformUi* ui, IsoformScene& scene);

   /// \brief the host table handed to plugins.
   const IsoformHostApi& hostApi() const;

private:
   static void log(void* host, const char* message);
   static void addExporter(void* host, const IsoformExporter* exporter);
   static void addCommand(void* host, const IsoformCommand* command);
   static void addPanel(void* host, const IsoformPanel* panel);

   void loadPlugin(std::size_t index);
   void readState();
   void writeState() const;

   IsoformHostApi _api{};
   std::filesystem::path _folder;
   std::vector<PluginInfo> _plugins;
   std::vector<SharedLibrary> _libraries;
   std::vector<PluginExporterEntry> _exporters;
   std::vector<PluginCommandEntry> _commands;
   std::vector<PluginPanelEntry> _panels;
   std::size_t _current = 0;  //!< the plugin being loaded or called, for its log messages
};

/// \brief the plugins folder next to the running program.
std::filesystem::path pluginFolderNextToProgram();

#endif  // PLUGINMANAGER_H
