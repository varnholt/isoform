#ifndef SCENEHISTORY_H
#define SCENEHISTORY_H

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

/// \brief earlier versions of a scene file, kept when the command line tools and the agent tools overwrite it.
///
/// The versions lie in a ".isoform-history" folder next to the scene, newest first: "<file name>.1" is the version
/// before the last change, "<file name>.2" the one before that, up to max_versions. Undoing a change puts the newest
/// version back and keeps the replaced file as "<file name>.undone", so an undo can itself be taken back by hand.
namespace scenehistory
{
/// \brief how many earlier versions are kept per scene file.
constexpr int max_versions = 10;

/// \brief returns the folder that holds a scene file's earlier versions.
std::filesystem::path folder(const std::filesystem::path& scene);

/// \brief returns the file of an earlier version, 1 being the newest.
std::filesystem::path versionPath(const std::filesystem::path& scene, int version);

/// \brief returns the file the last undo moved the replaced scene to.
std::filesystem::path undonePath(const std::filesystem::path& scene);

/// \brief keeps a copy of a scene file before it is overwritten; does nothing when the file does not exist yet.
/// The oldest version beyond max_versions is dropped.
/// \return an empty text, or what went wrong
std::string keep(const std::filesystem::path& scene);

/// \brief one kept version of a scene file.
struct Version
{
   int number = 0;  //!< 1 is the newest
   std::filesystem::path path;
   std::filesystem::file_time_type written;
};

/// \brief returns the kept versions of a scene file, newest first.
std::vector<Version> versions(const std::filesystem::path& scene);

/// \brief puts an earlier version back: steps 1 takes back the last change, 2 the last two. The scene as it was is
/// kept as undonePath, and the versions newer than the restored one are dropped, so the next undo goes further back.
/// \return an empty text, or what went wrong (then nothing changed)
std::string undo(const std::filesystem::path& scene, int steps = 1);
}  // namespace scenehistory

#endif  // SCENEHISTORY_H
