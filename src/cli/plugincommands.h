#ifndef PLUGINCOMMANDS_H
#define PLUGINCOMMANDS_H

#include <filesystem>
#include <string>

struct Mesh;

/// \brief the plugins folder the command line uses: the one given, else the one next to the program.
std::filesystem::path pluginFolderOrDefault(const std::string& given);

/// \brief isoform_cli plugins: lists the compiled plugins of the folder, their state and export formats.
int runPluginList(const std::filesystem::path& folder, bool json_output);

/// \brief writes the mesh with the plugin export format of this id; false with a reason in error.
bool writeWithPlugin(
   const std::filesystem::path& folder,
   const std::string& format,
   const Mesh& mesh,
   const std::filesystem::path& out,
   std::string& error
);

#endif  // PLUGINCOMMANDS_H
