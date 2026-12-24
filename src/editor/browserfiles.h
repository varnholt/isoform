#ifndef BROWSERFILES_H
#define BROWSERFILES_H

#include <filesystem>
#include <functional>
#include <optional>

#include "editor/filedialog.h"

/// Files in the browser build. A page cannot hand out paths on the user's disk, so files come and go through the
/// browser: a picked file is uploaded into the page's own file system, and a file saved into the download folder is
/// handed to the browser as a download. Elsewhere these do nothing.
namespace browserfiles
{
/// \brief shows the browser's file picker; the picked file arrives later through takePickedFile.
void pickFile(FileKind kind);

/// \brief the file picked for kind since the last call, already in the page's file system.
std::optional<std::filesystem::path> takePickedFile(FileKind kind);

/// \brief the folder whose files are downloaded once written.
std::filesystem::path downloadFolder();

/// \brief downloads every file in the download folder that was written since its last download and has not
/// changed for a frame; called once per frame.
void offerSavedFiles();

/// \brief writes the open scene into the given folder and returns the file, or nothing when it could not be written.
using SceneKeeper = std::function<std::optional<std::filesystem::path>(const std::filesystem::path& folder)>;

/// \brief sets what the page calls when its graphics context is lost, so it can keep the scene in browser storage
/// and bring it back after a reload (see web/shell.html).
void setSceneKeeper(SceneKeeper keeper);
}  // namespace browserfiles

#endif  // BROWSERFILES_H
