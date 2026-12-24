#include "editor/browserfiles.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace
{
struct Stamp
{
   std::filesystem::file_time_type time;
   std::uintmax_t size = 0;
   bool operator==(const Stamp&) const = default;
};

struct Watched
{
   Stamp seen;                    //!< at the last frame
   std::optional<Stamp> offered;  //!< at the last download
};

std::vector<std::pair<FileKind, std::filesystem::path>> picked_files;
browserfiles::SceneKeeper scene_keeper;
std::map<std::filesystem::path, Watched> watched_files;

const char* acceptedTypes(FileKind kind)
{
   switch (kind)
   {
      case FileKind::Scene:
         return ".isoform";
      case FileKind::Image:
         return "image/*";
      case FileKind::ShaderCode:
         return ".glsl";
      default:
         return "";
   }
}
}  // namespace

// called from the page once a picked file is in the page's file system
extern "C" EMSCRIPTEN_KEEPALIVE void browserFilePicked(int kind, const char* path)
{
   picked_files.emplace_back(static_cast<FileKind>(kind), std::filesystem::path(path));
}

// called from the page when its graphics context is lost: writes the open scene into the page's file system and
// returns where, so the page can keep it until the reload; an empty text when there is nothing to keep
extern "C" EMSCRIPTEN_KEEPALIVE const char* browserKeepScene()
{
   static std::string kept;
   kept.clear();
   if (scene_keeper)
   {
      if (const auto path = scene_keeper("/recovery"))
      {
         kept = path->string();
      }
   }
   return kept.c_str();
}

// clang-format off
EM_JS(void, showFilePicker, (int kind, const char* accept), {
   const input = document.createElement('input');
   input.type = 'file';
   input.accept = UTF8ToString(accept);
   input.onchange = async () => {
      const file = input.files[0];
      if (!file) {
         return;
      }
      const path = '/uploads/' + file.name;
      FS.mkdirTree('/uploads');
      FS.writeFile(path, new Uint8Array(await file.arrayBuffer()));
      const text = stringToNewUTF8(path);
      _browserFilePicked(kind, text);
      _free(text);
   };
   input.click();
});

EM_JS(void, downloadFile, (const char* path), {
   const name = UTF8ToString(path);
   const link = document.createElement('a');
   link.href = URL.createObjectURL(new Blob([FS.readFile(name)]));
   link.download = name.split('/').pop();
   link.click();
   setTimeout(() => URL.revokeObjectURL(link.href), 60000);
});
// clang-format on

namespace browserfiles
{
void pickFile(FileKind kind)
{
   showFilePicker(static_cast<int>(kind), acceptedTypes(kind));
}

std::optional<std::filesystem::path> takePickedFile(FileKind kind)
{
   for (auto it = picked_files.begin(); it != picked_files.end(); ++it)
   {
      if (it->first == kind)
      {
         auto path = std::move(it->second);
         picked_files.erase(it);
         return path;
      }
   }
   return std::nullopt;
}

std::filesystem::path downloadFolder()
{
   return "/downloads";
}

void offerSavedFiles()
{
   std::error_code error;
   for (const auto& entry : std::filesystem::directory_iterator(downloadFolder(), error))
   {
      if (!entry.is_regular_file(error))
      {
         continue;
      }
      const Stamp stamp{entry.last_write_time(error), entry.file_size(error)};
      Watched& watched = watched_files[entry.path()];
      // a file still being written changes from one frame to the next
      const bool settled = (stamp == watched.seen);
      watched.seen = stamp;
      if (settled && (watched.offered != stamp))
      {
         watched.offered = stamp;
         downloadFile(entry.path().string().c_str());
      }
   }
}

void setSceneKeeper(SceneKeeper keeper)
{
   scene_keeper = std::move(keeper);
}
}  // namespace browserfiles

#else

namespace browserfiles
{
void pickFile(FileKind)
{
}

std::optional<std::filesystem::path> takePickedFile(FileKind)
{
   return std::nullopt;
}

std::filesystem::path downloadFolder()
{
   return {};
}

void offerSavedFiles()
{
}

void setSceneKeeper(SceneKeeper)
{
}
}  // namespace browserfiles

#endif
