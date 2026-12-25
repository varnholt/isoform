#include "editor/browserfiles.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>

#include <map>
#include <string>
#include <string_view>
#include <utility>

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

// a moment without changes, so a drag or a run of typing is kept once at its end
constexpr double keep_after_ms = 1000.0;

struct KeptScene
{
   std::optional<browserfiles::SceneVersion> kept;  //!< none before the first frame
   browserfiles::SceneVersion seen;
   double seen_since_ms = 0.0;
};

std::map<std::string, std::filesystem::path, std::less<>> picked_files;  //!< by requester
browserfiles::SceneKeeper scene_keeper;
KeptScene kept_scene;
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
extern "C" EMSCRIPTEN_KEEPALIVE void browserFilePicked(const char* requester, const char* path)
{
   picked_files[requester] = std::filesystem::path(path);
}

// called from the page when it keeps the scene in browser storage: writes the open scene into the page's file system
// and returns where; an empty text when there is nothing to keep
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
EM_JS(void, showFilePicker, (const char* accept, const char* requester_text), {
   const requester = UTF8ToString(requester_text);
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
      const requester_copy = stringToNewUTF8(requester);
      const text = stringToNewUTF8(path);
      _browserFilePicked(requester_copy, text);
      _free(text);
      _free(requester_copy);
   };
   input.click();
});

// the page's keptScene (web/shell.html) is missing where the program runs without the page, e.g. in the tests; the
// page tells the user itself when the scene cannot be kept
EM_JS(void, keepSceneInStorage, (), {
   if (typeof keptScene !== 'undefined') {
      keptScene.keep().catch(() => {});
   }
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
void pickFile(FileKind kind, std::string_view requester)
{
   showFilePicker(acceptedTypes(kind), std::string(requester).c_str());
}

std::optional<std::filesystem::path> takePickedFile(std::string_view requester)
{
   const auto it = picked_files.find(requester);
   if (it == picked_files.end())
   {
      return std::nullopt;
   }
   auto path = std::move(it->second);
   picked_files.erase(it);
   return path;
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

void keepSceneWhenSettled(SceneVersion version)
{
   const double now_ms = emscripten_get_now();
   if (!kept_scene.kept.has_value())
   {
      kept_scene = {version, version, now_ms};
      return;
   }
   if (version != kept_scene.seen)
   {
      kept_scene.seen = version;
      kept_scene.seen_since_ms = now_ms;
      return;
   }
   if ((version == *kept_scene.kept) || ((now_ms - kept_scene.seen_since_ms) < keep_after_ms))
   {
      return;
   }
   kept_scene.kept = version;
   keepSceneInStorage();
}
}  // namespace browserfiles

#else

namespace browserfiles
{
void pickFile(FileKind, std::string_view)
{
}

std::optional<std::filesystem::path> takePickedFile(std::string_view)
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

void keepSceneWhenSettled(SceneVersion)
{
}
}  // namespace browserfiles

#endif
