#include "editor/filedialog.h"

#include "editor/browserfiles.h"

#ifdef _WIN32
// windows.h first: commdlg.h relies on its definitions.
#include <windows.h>

#include <commdlg.h>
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

std::optional<std::filesystem::path> askForFileToOpen(FileKind kind)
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
#elif defined(__EMSCRIPTEN__)
// The browser picks files asynchronously: the picked file arrives a few frames later through
// browserfiles::takePickedFile. A file saved into the download folder is downloaded once written.
std::optional<std::filesystem::path> askForFileToOpen(FileKind kind)
{
   browserfiles::pickFile(kind);
   return std::nullopt;
}

std::optional<std::filesystem::path> askForFileToSave(FileKind, const std::wstring& suggested_name)
{
   return browserfiles::downloadFolder() / std::filesystem::path(suggested_name).filename();
}
#else
std::optional<std::filesystem::path> askForFileToOpen(FileKind)
{
   return std::nullopt;
}

std::optional<std::filesystem::path> askForFileToSave(FileKind, const std::wstring&)
{
   return std::nullopt;
}
#endif
