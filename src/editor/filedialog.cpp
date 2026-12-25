#include "editor/filedialog.h"

#include "editor/browserfiles.h"

#ifdef _WIN32
// windows.h first: commdlg.h relies on its definitions.
#include <windows.h>

#include <commdlg.h>
#else
#include <cstdio>
#include <cstdlib>
#endif

#ifdef _WIN32
namespace
{
struct FileFilter
{
   const wchar_t* filter;
   const wchar_t* extension;
};

FileFilter filterFor(FileKind kind)
{
   switch (kind)
   {
      case FileKind::Image:
         return {L"Reference images (*.png, *.jpg, *.bmp)\0*.png;*.jpg;*.jpeg;*.bmp\0All files\0*.*\0", L"png"};
      case FileKind::Scene:
         return {L"isoform scenes (*.isoform)\0*.isoform\0All files\0*.*\0", L"isoform"};
      case FileKind::ShaderCode:
         return {L"GLSL shaders (*.glsl)\0*.glsl\0All files\0*.*\0", L"glsl"};
      case FileKind::Obj:
         return {L"Wavefront OBJ (*.obj)\0*.obj\0", L"obj"};
      case FileKind::PrintedMesh:
         return {L"STL meshes (*.stl)\0*.stl\0All files\0*.*\0", L"stl"};
      case FileKind::TexturedAsset:
         return {L"glTF binary (*.glb)\0*.glb\0Wavefront OBJ with textures (*.obj)\0*.obj\0", L"glb"};
      case FileKind::Other:
         break;
   }
   return {L"All files\0*.*\0", L""};
}
}  // namespace

std::optional<std::filesystem::path> askForFileToOpen(FileKind kind, std::string_view)
{
   wchar_t file[MAX_PATH] = {};
   OPENFILENAMEW dialog{};
   dialog.lStructSize = sizeof(dialog);
   dialog.lpstrFilter = filterFor(kind).filter;
   dialog.lpstrFile = file;
   dialog.nMaxFile = MAX_PATH;
   dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
   if (!GetOpenFileNameW(&dialog))
   {
      return std::nullopt;
   }
   return std::filesystem::path(file);
}

std::optional<std::filesystem::path> askForFileToSave(FileKind kind, const std::wstring& suggested_name)
{
   wchar_t file[MAX_PATH] = {};
   suggested_name.copy(file, MAX_PATH - 1);
   const FileFilter filter = filterFor(kind);
   OPENFILENAMEW dialog{};
   dialog.lStructSize = sizeof(dialog);
   dialog.lpstrFilter = filter.filter;
   dialog.lpstrFile = file;
   dialog.nMaxFile = MAX_PATH;
   dialog.lpstrDefExt = filter.extension;
   dialog.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
   if (!GetSaveFileNameW(&dialog))
   {
      return std::nullopt;
   }
   return std::filesystem::path(file);
}

std::optional<std::string> fileDialogProblem()
{
   return std::nullopt;
}
#elif defined(__linux__)
// Linux has no system file dialog API; the desktop's own dialog programs are used instead: zenity (GNOME, most
// desktops) or kdialog (KDE). They print the chosen path and exit with a non-zero status when cancelled.
namespace
{
struct FileFilter
{
   const char* description;
   const char* patterns;   //!< space separated
   const char* extension;  //!< added when the chosen name has none, empty for none
};

FileFilter filterFor(FileKind kind)
{
   switch (kind)
   {
      case FileKind::Image:
         return {"Reference images", "*.png *.jpg *.jpeg *.bmp", ""};
      case FileKind::Scene:
         return {"isoform scenes", "*.isoform", ".isoform"};
      case FileKind::ShaderCode:
         return {"GLSL shaders", "*.glsl", ".glsl"};
      case FileKind::Obj:
         return {"Wavefront OBJ", "*.obj", ".obj"};
      case FileKind::PrintedMesh:
         return {"STL meshes", "*.stl", ".stl"};
      case FileKind::TexturedAsset:
         return {"glTF binary or OBJ with textures", "*.glb *.obj", ".glb"};
      case FileKind::Other:
         break;
   }
   return {"All files", "*", ""};
}

/// wraps text in single quotes for the shell, so spaces and quotes in file names are kept
std::string quoted(const std::string& text)
{
   std::string result = "'";
   for (const char c : text)
   {
      result += (c == '\'') ? std::string("'\\''") : std::string(1, c);
   }
   return result + "'";
}

bool hasProgram(const char* name)
{
   return std::system((std::string("command -v ") + name + " >/dev/null 2>&1").c_str()) == 0;
}

/// the dialog program to use, empty when none is installed
std::string dialogProgram()
{
   static const std::string program = hasProgram("zenity") ? "zenity" : (hasProgram("kdialog") ? "kdialog" : "");
   return program;
}

/// runs a dialog command and returns the path it printed, nothing when it was cancelled
std::optional<std::filesystem::path> runDialog(const std::string& command)
{
   FILE* pipe = popen((command + " 2>/dev/null").c_str(), "r");
   if (pipe == nullptr)
   {
      return std::nullopt;
   }
   std::string output;
   char buffer[512];
   while (std::fgets(buffer, sizeof(buffer), pipe) != nullptr)
   {
      output += buffer;
   }
   const int status = pclose(pipe);
   while (!output.empty() && ((output.back() == '\n') || (output.back() == '\r')))
   {
      output.pop_back();
   }
   if ((status != 0) || output.empty())
   {
      return std::nullopt;
   }
   return std::filesystem::path(output);
}

std::string startFolder()
{
   std::error_code error;
   const auto folder = std::filesystem::current_path(error);
   return error ? std::string(".") : folder.string();
}
}  // namespace

std::optional<std::filesystem::path> askForFileToOpen(FileKind kind, std::string_view)
{
   const FileFilter filter = filterFor(kind);
   const std::string program = dialogProgram();
   if (program == "zenity")
   {
      return runDialog(
         "zenity --file-selection --title='Open' --file-filter=" + quoted(std::string(filter.description) + " | " + filter.patterns) +
         " --file-filter='All files | *'"
      );
   }
   if (program == "kdialog")
   {
      return runDialog(
         "kdialog --getopenfilename " + quoted(startFolder()) + " " + quoted(std::string(filter.patterns) + "|" + filter.description)
      );
   }
   return std::nullopt;
}

std::optional<std::filesystem::path> askForFileToSave(FileKind kind, const std::wstring& suggested_name)
{
   const FileFilter filter = filterFor(kind);
   const std::string program = dialogProgram();
   const std::string suggested = (std::filesystem::path(startFolder()) / std::filesystem::path(suggested_name)).string();
   std::optional<std::filesystem::path> chosen;
   if (program == "zenity")
   {
      chosen = runDialog(
         "zenity --file-selection --save --confirm-overwrite --title='Save' --filename=" + quoted(suggested) +
         " --file-filter=" + quoted(std::string(filter.description) + " | " + filter.patterns)
      );
   }
   else if (program == "kdialog")
   {
      chosen = runDialog(
         "kdialog --getsavefilename " + quoted(suggested) + " " + quoted(std::string(filter.patterns) + "|" + filter.description)
      );
   }
   if (chosen && !chosen->has_extension() && (filter.extension[0] != '\0'))
   {
      chosen->replace_extension(filter.extension);
   }
   return chosen;
}

std::optional<std::string> fileDialogProblem()
{
   if (dialogProgram().empty())
   {
      return "File dialogs need zenity or kdialog. Install one of them (for example: sudo apt install zenity).";
   }
   return std::nullopt;
}
#elif defined(__EMSCRIPTEN__)
// The browser picks files asynchronously: the picked file arrives a few frames later through
// takeArrivedFile. A file saved into the download folder is downloaded once written.
std::optional<std::filesystem::path> askForFileToOpen(FileKind kind, std::string_view requester)
{
   browserfiles::pickFile(kind, requester);
   return std::nullopt;
}

std::optional<std::filesystem::path> askForFileToSave(FileKind, const std::wstring& suggested_name)
{
   return browserfiles::downloadFolder() / std::filesystem::path(suggested_name).filename();
}

std::optional<std::string> fileDialogProblem()
{
   return std::nullopt;
}
#else
std::optional<std::filesystem::path> askForFileToOpen(FileKind, std::string_view)
{
   return std::nullopt;
}

std::optional<std::filesystem::path> askForFileToSave(FileKind, const std::wstring&)
{
   return std::nullopt;
}

std::optional<std::string> fileDialogProblem()
{
   return "File dialogs are not available on this system yet.";
}
#endif

std::optional<std::filesystem::path> takeArrivedFile(std::string_view requester)
{
   return browserfiles::takePickedFile(requester);
}

bool filesOutliveSession()
{
#ifdef __EMSCRIPTEN__
   return false;
#else
   return true;
#endif
}

bool reachesUser(const std::filesystem::path& file)
{
#ifdef __EMSCRIPTEN__
   return file.parent_path() == browserfiles::downloadFolder();
#else
   return !file.empty();
#endif
}
