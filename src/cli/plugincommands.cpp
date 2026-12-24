#include "cli/plugincommands.h"

#include <cstdio>
#include <iostream>
#include <nlohmann/json.hpp>

#include "plugins/pluginmanager.h"

std::filesystem::path pluginFolderOrDefault(const std::string& given)
{
   return given.empty() ? pluginFolderNextToProgram() : std::filesystem::path(given);
}

int runPluginList(const std::filesystem::path& folder, bool json_output)
{
   PluginManager manager;
   manager.load(folder);
   nlohmann::json plugins = nlohmann::json::array();
   for (std::size_t index = 0; index < manager.plugins().size(); ++index)
   {
      const PluginInfo& info = manager.plugins()[index];
      nlohmann::json formats = nlohmann::json::array();
      for (const PluginExporterEntry& exporter : manager.exporters())
      {
         if (exporter.plugin == index)
         {
            formats.push_back({{"id", exporter.id}, {"label", exporter.label}, {"extension", exporter.extension}});
         }
      }
      plugins.push_back(
         {{"name", info.name},
          {"enabled", info.enabled},
          {"loaded", info.loaded},
          {"error", info.error},
          {"messages", info.messages},
          {"export_formats", formats}}
      );
   }
   if (json_output)
   {
      std::cout << nlohmann::json{{"folder", folder.string()}, {"plugins", plugins}}.dump(1) << "\n";
      return EXIT_SUCCESS;
   }
   std::printf("plugins in %s:\n", folder.string().c_str());
   for (const auto& plugin : plugins)
   {
      const std::string error = plugin["error"];
      const char* state = !error.empty() ? error.c_str() : (plugin["loaded"].get<bool>() ? "on" : "off");
      std::printf("  %s: %s\n", plugin["name"].get<std::string>().c_str(), state);
      for (const auto& format : plugin["export_formats"])
      {
         std::printf(
            "    export --format %s  (%s, %s)\n",
            format["id"].get<std::string>().c_str(),
            format["label"].get<std::string>().c_str(),
            format["extension"].get<std::string>().c_str()
         );
      }
   }
   return EXIT_SUCCESS;
}

bool writeWithPlugin(
   const std::filesystem::path& folder,
   const std::string& format,
   const Mesh& mesh,
   const std::filesystem::path& out,
   std::string& error
)
{
   PluginManager manager;
   manager.load(folder);
   const PluginExporterEntry* exporter = manager.findExporter(format);
   if (exporter == nullptr)
   {
      error = "no export format '" + format + "' in the plugins of " + folder.string() + " (isoform_cli plugins lists them)";
      return false;
   }
   return manager.runExporter(*exporter, mesh, out, error);
}
