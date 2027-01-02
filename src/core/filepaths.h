#pragma once
#include <filesystem>
#include <string>
#include <string_view>

/// \brief returns the path as UTF-8 text, for the interface, logs and files.
std::string pathToUtf8(const std::filesystem::path& path);

/// \brief returns the path that UTF-8 text names.
std::filesystem::path pathFromUtf8(std::string_view text);

/// \brief returns the folder that holds the running program; the current folder where the system does not say.
std::filesystem::path programFolder();

/// \brief returns the folder that holds the settings, the window layout and the user's own nodes: programFolder(),
/// except on macOS, where it is ~/Library/Application Support/Isoform (made when missing): an app bundle must not
/// change, and Finder starts apps in /.
std::filesystem::path settingsFolder();
