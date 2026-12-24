#include "plugins/pluginmanager.h"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <system_error>

#include "plugins/pluginviews.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{
constexpr const char* state_file = "plugins.json";

std::string text(const char* value)
{
   return (value != nullptr) ? value : "";
}

std::string utf8(const std::filesystem::path& path)
{
   const auto bytes = path.u8string();
   return {bytes.begin(), bytes.end()};
}

void uiTextNone(IsoformUi*, const char*)
{
}

int uiButtonNone(IsoformUi*, const char*)
{
   return 0;
}

int uiCheckboxNone(IsoformUi*, const char*, int*)
{
   return 0;
}

int uiSliderNone(IsoformUi*, const char*, float*, float, float)
{
   return 0;
}
}  // namespace

PluginManager::PluginManager()
{
   _api.api_version = ISOFORM_PLUGIN_API_VERSION;
   _api.struct_size = sizeof(IsoformHostApi);
   _api.host = this;
   _api.log = log;
   _api.add_exporter = addExporter;
   _api.add_command = addCommand;
   _api.add_panel = addPanel;
   fillViewFunctions(_api);
   setUiFunctions({});
}

void PluginManager::setUiFunctions(const PluginUiFunctions& ui)
{
   // hosts without panels (the command line tool) still hand out callable functions
   _api.ui_text = (ui.text != nullptr) ? ui.text : uiTextNone;
   _api.ui_button = (ui.button != nullptr) ? ui.button : uiButtonNone;
   _api.ui_checkbox = (ui.checkbox != nullptr) ? ui.checkbox : uiCheckboxNone;
   _api.ui_slider_float = (ui.slider_float != nullptr) ? ui.slider_float : uiSliderNone;
}

void PluginManager::load(const std::filesystem::path& folder)
{
   _folder = folder;
   std::error_code error;
   if (!std::filesystem::is_directory(folder, error))
   {
      return;
   }
   std::vector<std::filesystem::path> files;
   for (const auto& entry : std::filesystem::directory_iterator(folder, error))
   {
      if (entry.is_regular_file() && SharedLibrary::hasLibraryExtension(entry.path()))
      {
         files.push_back(entry.path());
      }
   }
   std::ranges::sort(files);
   for (const auto& file : files)
   {
      PluginInfo info;
      info.name = utf8(file.stem());
      info.path = file;
      _plugins.push_back(std::move(info));
   }
   _libraries.resize(_plugins.size());
   readState();
   for (std::size_t index = 0; index < _plugins.size(); ++index)
   {
      if (_plugins[index].enabled)
      {
         loadPlugin(index);
      }
   }
}

void PluginManager::loadPlugin(std::size_t index)
{
   PluginInfo& info = _plugins[index];
   SharedLibrary& library = _libraries[index];
   if (!library.open(info.path, info.error))
   {
      return;
   }
   const auto version_function = reinterpret_cast<IsoformPluginApiVersionFunction>(library.symbol("isoform_plugin_api_version"));
   const auto load_function = reinterpret_cast<IsoformPluginLoadFunction>(library.symbol("isoform_plugin_load"));
   if ((version_function == nullptr) || (load_function == nullptr))
   {
      info.error = "not an Isoform plugin: it lacks isoform_plugin_api_version or isoform_plugin_load";
      return;
   }
   const uint32_t version = version_function();
   if (version != ISOFORM_PLUGIN_API_VERSION)
   {
      info.error =
         "made for plugin interface " + std::to_string(version) + ", this Isoform speaks " + std::to_string(ISOFORM_PLUGIN_API_VERSION);
      return;
   }
   _current = index;
   if (load_function(&_api) == 0)
   {
      info.error = "the plugin refused to load";
      // keep nothing it registered before giving up
      std::erase_if(_exporters, [index](const auto& entry) { return entry.plugin == index; });
      std::erase_if(_commands, [index](const auto& entry) { return entry.plugin == index; });
      std::erase_if(_panels, [index](const auto& entry) { return entry.plugin == index; });
      return;
   }
   info.loaded = true;
}

const std::vector<PluginInfo>& PluginManager::plugins() const
{
   return _plugins;
}

const std::vector<PluginExporterEntry>& PluginManager::exporters() const
{
   return _exporters;
}

const std::vector<PluginCommandEntry>& PluginManager::commands() const
{
   return _commands;
}

const std::vector<PluginPanelEntry>& PluginManager::panels() const
{
   return _panels;
}

bool PluginManager::isActive(std::size_t plugin) const
{
   return (plugin < _plugins.size()) && _plugins[plugin].loaded && _plugins[plugin].enabled;
}

void PluginManager::setEnabled(std::size_t plugin, bool enabled)
{
   if (plugin >= _plugins.size())
   {
      return;
   }
   _plugins[plugin].enabled = enabled;
   writeState();
}

const PluginExporterEntry* PluginManager::findExporter(const std::string& id) const
{
   const auto found = std::ranges::find_if(_exporters, [&](const auto& entry) { return (entry.id == id) && isActive(entry.plugin); });
   return (found != _exporters.end()) ? &*found : nullptr;
}

bool PluginManager::runExporter(
   const PluginExporterEntry& exporter,
   const Mesh& mesh,
   const std::filesystem::path& file,
   std::string& error
)
{
   IsoformExportJob job;
   job.path = utf8(file);
   job.mesh = &mesh;
   _current = exporter.plugin;
   if (exporter.write(exporter.user_data, &job) != 0)
   {
      return true;
   }
   error = job.error.empty() ? _plugins[exporter.plugin].name + " could not write the file" : job.error;
   return false;
}

void PluginManager::runCommand(const PluginCommandEntry& command, IsoformScene& scene)
{
   _current = command.plugin;
   command.run(command.user_data, &scene);
}

void PluginManager::drawPanel(const PluginPanelEntry& panel, IsoformUi* ui, IsoformScene& scene)
{
   _current = panel.plugin;
   panel.draw(panel.user_data, ui, &scene);
}

const IsoformHostApi& PluginManager::hostApi() const
{
   return _api;
}

void PluginManager::log(void* host, const char* message)
{
   auto* manager = static_cast<PluginManager*>(host);
   if (manager->_current < manager->_plugins.size())
   {
      manager->_plugins[manager->_current].messages.push_back(text(message));
   }
}

void PluginManager::addExporter(void* host, const IsoformExporter* exporter)
{
   auto* manager = static_cast<PluginManager*>(host);
   if ((exporter == nullptr) || (exporter->write == nullptr) || (text(exporter->id).empty()))
   {
      log(host, "an exporter without id or write function was ignored");
      return;
   }
   if (manager->findExporter(exporter->id) != nullptr)
   {
      log(host, ("exporter id '" + text(exporter->id) + "' is taken; ignored").c_str());
      return;
   }
   manager->_exporters.push_back(
      {manager->_current, exporter->id, text(exporter->label), text(exporter->extension), exporter->user_data, exporter->write}
   );
}

void PluginManager::addCommand(void* host, const IsoformCommand* command)
{
   auto* manager = static_cast<PluginManager*>(host);
   if ((command == nullptr) || (command->run == nullptr) || (text(command->menu_path).find('/') == std::string::npos))
   {
      log(host, "a command without run function or \"Menu/Label\" path was ignored");
      return;
   }
   manager->_commands.push_back({manager->_current, command->menu_path, text(command->tooltip), command->user_data, command->run});
}

void PluginManager::addPanel(void* host, const IsoformPanel* panel)
{
   auto* manager = static_cast<PluginManager*>(host);
   if ((panel == nullptr) || (panel->draw == nullptr) || text(panel->title).empty())
   {
      log(host, "a panel without title or draw function was ignored");
      return;
   }
   manager->_panels.push_back({manager->_current, panel->title, panel->user_data, panel->draw});
}

void PluginManager::readState()
{
   std::ifstream file(_folder / state_file);
   if (!file)
   {
      return;
   }
   const nlohmann::json json = nlohmann::json::parse(file, nullptr, false);
   if (!json.is_object() || !json.contains("disabled") || !json["disabled"].is_array())
   {
      return;
   }
   for (const auto& entry : json["disabled"])
   {
      if (!entry.is_string())
      {
         continue;
      }
      for (PluginInfo& info : _plugins)
      {
         info.enabled = info.enabled && (info.name != entry.get<std::string>());
      }
   }
}

void PluginManager::writeState() const
{
   nlohmann::json json;
   json["disabled"] = nlohmann::json::array();
   for (const PluginInfo& info : _plugins)
   {
      if (!info.enabled)
      {
         json["disabled"].push_back(info.name);
      }
   }
   // a failed write only costs the choice at the next start
   std::ofstream file(_folder / state_file);
   file << json.dump(1) << "\n";
}

std::filesystem::path pluginFolderNextToProgram()
{
#ifdef _WIN32
   wchar_t buffer[MAX_PATH] = {};
   const DWORD length = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
   if ((length > 0) && (length < MAX_PATH))
   {
      return std::filesystem::path(buffer).parent_path() / "plugins";
   }
#else
   std::error_code error;
   const auto program = std::filesystem::read_symlink("/proc/self/exe", error);
   if (!error)
   {
      return program.parent_path() / "plugins";
   }
#endif
   return std::filesystem::current_path() / "plugins";
}
