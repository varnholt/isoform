#ifndef FILEDIALOG_H
#define FILEDIALOG_H

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

/// \brief the kinds of file the editor asks for.
enum class FileKind
{
   Scene,  //!< .isoform
   Image,
   ShaderCode,  //!< .glsl
   Obj,
   PrintedMesh,    //!< .stl
   TexturedAsset,  //!< .glb or .obj with texture maps
   Other,          //!< any file, e.g. a plugin's export format; the suggested name carries the extension
};

/// \brief asks for a file to open with the system dialog; empty when cancelled or unavailable.
/// \param requester names the control that asks. The browser's picker answers a few frames later: then this returns
/// nothing and the file arrives through takeArrivedFile(requester).
std::optional<std::filesystem::path> askForFileToOpen(FileKind kind, std::string_view requester);

/// \brief the file picked for requester since the last call when the dialog answers late (the browser); call it every
/// frame the asking control is drawn. Elsewhere the dialog answers at once and this returns nothing.
std::optional<std::filesystem::path> takeArrivedFile(std::string_view requester);

/// \brief returns false where files are gone once the program ends (the browser page loses its files on a reload), so
/// lists of recent files would only point at missing files.
bool filesOutliveSession();

/// \brief returns true when writing to file reaches the user. In the browser only files written into the download
/// folder are handed over; a scene that was picked or is an example has to be saved under a new name.
bool reachesUser(const std::filesystem::path& file);

/// \brief asks where to save a file, suggesting a name; empty when cancelled or unavailable.
std::optional<std::filesystem::path> askForFileToSave(FileKind kind, const std::wstring& suggested_name);

/// \brief why the file dialogs cannot open on this system (Linux without zenity or kdialog), nothing when they can.
std::optional<std::string> fileDialogProblem();

#endif  // FILEDIALOG_H
