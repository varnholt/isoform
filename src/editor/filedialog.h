#ifndef FILEDIALOG_H
#define FILEDIALOG_H

#include <filesystem>
#include <optional>
#include <string>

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
std::optional<std::filesystem::path> askForFileToOpen(FileKind kind);

/// \brief asks where to save a file, suggesting a name; empty when cancelled or unavailable.
std::optional<std::filesystem::path> askForFileToSave(FileKind kind, const std::wstring& suggested_name);

/// \brief why the file dialogs cannot open on this system (Linux without zenity or kdialog), nothing when they can.
std::optional<std::string> fileDialogProblem();

#endif  // FILEDIALOG_H
