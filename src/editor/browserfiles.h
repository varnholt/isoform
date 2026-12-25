#ifndef BROWSERFILES_H
#define BROWSERFILES_H

#include <filesystem>
#include <functional>
#include <optional>
#include <string_view>

#include "editor/filedialog.h"

/// Files in the browser build. A page cannot hand out paths on the user's disk, so files come and go through the
/// browser: a picked file is uploaded into the page's own file system, and a file saved into the download folder is
/// handed to the browser as a download. Elsewhere these do nothing.
namespace browserfiles
{
/// \brief the requester that receives scenes opened by the page itself, e.g. the scene kept from the last visit.
inline constexpr std::string_view scene_requester = "scene";

/// \brief shows the browser's file picker; the picked file arrives later through takePickedFile(requester).
void pickFile(FileKind kind, std::string_view requester);

/// \brief the file picked for requester since the last call, already in the page's file system. A newer pick for the
/// same requester replaces one that was not taken yet.
std::optional<std::filesystem::path> takePickedFile(std::string_view requester);

/// \brief the folder whose files are downloaded once written.
std::filesystem::path downloadFolder();

/// \brief downloads every file in the download folder that was written since its last download and has not
/// changed for a frame; called once per frame.
void offerSavedFiles();

/// \brief writes the open scene into the given folder and returns the file, or nothing when it could not be written.
using SceneKeeper = std::function<std::optional<std::filesystem::path>(const std::filesystem::path& folder)>;

/// \brief sets how the open scene is written when the page keeps it in browser storage (see web/shell.html), so a
/// reload, a new visit or a lost graphics context brings it back.
void setSceneKeeper(SceneKeeper keeper);

/// \brief identifies a state of the open scene: it changes with every edit, undo, New and Open.
struct SceneVersion
{
   int generation = 0;
   int revision = 0;
   bool operator==(const SceneVersion&) const = default;
};

/// \brief keeps the open scene in browser storage once it has not changed for a moment; called once per frame. The
/// scene the page starts with is not kept, so a visit without edits does not replace the work of an earlier one.
void keepSceneWhenSettled(SceneVersion version);
}  // namespace browserfiles

#endif  // BROWSERFILES_H
