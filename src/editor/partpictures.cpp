#include "editor/partpictures.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <utility>

#include "core/embeddedfiles.h"
#include "core/filepaths.h"
#include "core/nodefile.h"
#include "core/tilesubject.h"
#include "gpu/image.h"
#include "gpu/programbinarycache.h"

namespace
{
constexpr auto refining_per_frame = std::chrono::milliseconds(8);

std::filesystem::path userFolder()
{
#if defined(__EMSCRIPTEN__)
   return {};
#else
   const auto shaders = programbinarycache::userFolder();
   return shaders.empty() ? shaders : (shaders.parent_path() / "tile_pictures");
#endif
}

iconpicture::Picture builtIn(const std::string& id)
{
   const auto png = embeddedText(tilesubject::picturePath(id));
   if (png.empty())
   {
      return {};
   }
   const auto pixels = decodePixels(png);
   std::vector<std::uint8_t> greys(pixels.rgba.size() / 4);
   for (std::size_t i = 0; i < greys.size(); ++i)
   {
      greys[i] = pixels.rgba[i * 4];
   }
   return iconpicture::fromGreys(greys);
}

iconpicture::Picture readPicture(const std::filesystem::path& path)
{
   std::ifstream file(path, std::ios::binary);
   return iconpicture::fromGreys(std::vector<std::uint8_t>((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()));
}

/// \brief writes beside the target first, so a second running Isoform never reads half a picture. A failure only costs
/// drawing the picture again at the next start.
void writePicture(const std::filesystem::path& path, const iconpicture::Picture& picture)
{
   std::error_code error;
   std::filesystem::create_directories(path.parent_path(), error);
   auto partial = path;
   partial += ".part";
   {
      const auto greys = iconpicture::toGreys(picture);
      std::ofstream file(partial, std::ios::binary);
      file.write(reinterpret_cast<const char*>(greys.data()), static_cast<std::streamsize>(greys.size()));
      if (!file)
      {
         return;
      }
   }
   std::filesystem::rename(partial, path, error);
}

/// \brief removes the shape's earlier pictures: files named like the kept one except for the key.
void removeOlder(const std::filesystem::path& kept, const std::string& id)
{
   std::error_code error;
   const auto name = pathToUtf8(kept.filename());
   std::vector<std::filesystem::path> older;
   for (std::filesystem::directory_iterator it(kept.parent_path(), error), end; !error && (it != end); it.increment(error))
   {
      const auto other = pathToUtf8(it->path().filename());
      if ((other != name) && (other.size() == name.size()) && other.starts_with(id + "_") && other.ends_with(".tile"))
      {
         older.push_back(it->path());
      }
   }
   for (const auto& path : older)
   {
      std::filesystem::remove(path, error);
   }
}
}  // namespace

void PartPictures::hold(bool held)
{
   _held = held;
}

void PartPictures::forgetChanged(const NodeLibrary& library)
{
   if (_library_revision == library.revision())
   {
      return;
   }
   _library_revision = library.revision();
   _drawing.clear();
   std::erase_if(
      _codes,
      [&](const auto& looked_for)
      {
         if (userparts::isPartId(looked_for.first))
         {
            return true;  // it may use the shape that changed; an unchanged picture is found again on disk
         }
         const auto* type = library.find(looked_for.first);
         if ((type == nullptr) || !nodefile::isUserNode(*type))
         {
            _tiles.erase(looked_for.first);
            return true;
         }
         // a changed shape shows its old picture until the new one is there
         return nodefile::write(*type) != looked_for.second;
      }
   );
}

void PartPictures::prepare(const NodeLibrary& library, LogWindow& log, const std::vector<const NodeType*>& shown, const UserParts* parts)
{
   forgetChanged(library);
   if (!_drawing.empty())
   {
      finish(library, log);
      return;
   }
   for (const NodeType* type : shown)
   {
      const auto* part = (parts != nullptr) ? parts->find(type->id) : nullptr;
      const auto looked_for = _codes.find(type->id);
      const bool known = (looked_for != _codes.end()) && ((part == nullptr) || (looked_for->second == std::to_string(part->revision)));
      if (known || ((part == nullptr) && !nodefile::isUserNode(*type)))
      {
         continue;
      }
      _busy_frame = ImGui::GetFrameCount();
      if (!_initialized)
      {
         _initialized = true;
         _folder = userFolder();
         std::string error;
         if (!_preview.initialize(error))
         {
            log.add(LogWindow::Level::Error, "Pictures of your shapes: " + error);
         }
      }
      auto subject = (part != nullptr) ? tilesubject::forPart(type->id, part->object, library) : tilesubject::forNode(*type, library);
      _drawing_code = (part != nullptr) ? std::to_string(part->revision) : nodefile::write(*type);
      _drawing_file = _folder.empty() ? _folder : (_folder / pathFromUtf8(type->id + "_" + subject.key + ".tile"));
      if (auto kept = _drawing_file.empty() ? iconpicture::Picture() : readPicture(_drawing_file); kept.size > 0)
      {
         _tiles[type->id].set(std::move(kept));
         _codes[type->id] = _drawing_code;
         continue;
      }
      if (_held)
      {
         return;
      }
      _drawing = type->id;
      _drawing_name = type->name;
      _preview.start(std::move(subject), library);
      return;
   }
}

void PartPictures::finish(const NodeLibrary& library, LogWindow& log)
{
   _busy_frame = ImGui::GetFrameCount();
   const auto done = _held ? std::nullopt : _preview.poll(library);
   if (!done)
   {
      return;
   }
   if (*done)
   {
      auto picture = iconpicture::cropped(_preview.picture());
      if (!_drawing_file.empty())
      {
         writePicture(_drawing_file, picture);
         removeOlder(_drawing_file, _drawing);
      }
      _tiles[_drawing].set(std::move(picture));
   }
   else
   {
      log.add(
         LogWindow::Level::Error, "Picture of " + _drawing_name + ": " + (_preview.error().empty() ? "nothing to show" : _preview.error())
      );
   }
   _codes[_drawing] = _drawing_code;
   _drawing.clear();
}

void PartPictures::draw(ImDrawList* target, const std::string& id, const ImVec2& min, float side)
{
   if (!ImGui::IsRectVisible(min, {min.x + side, min.y + side}))
   {
      return;
   }
   // a few tiles a frame are made ready, so a panel full of new ones does not hold up the editor; while the size slider
   // moves, the others are shown scaled
   const int frame = ImGui::GetFrameCount();
   if (std::exchange(_refined_frame, frame) != frame)
   {
      _refining = {};
   }
   const bool may_refine = _refining < refining_per_frame;
   const auto started = std::chrono::steady_clock::now();
   auto tile = _tiles.find(id);
   if (tile == _tiles.end())
   {
      if (!may_refine)
      {
         _busy_frame = frame;
         return;
      }
      tile = _tiles.try_emplace(id).first;
      tile->second.set(builtIn(id));
   }
   if (!tile->second.draw(target, min, side, may_refine))
   {
      _busy_frame = frame;
   }
   _refining += std::chrono::steady_clock::now() - started;
}

bool PartPictures::isBusy() const
{
   return _busy_frame == ImGui::GetFrameCount();
}
