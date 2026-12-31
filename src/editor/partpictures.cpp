#include "editor/partpictures.h"

#include <imgui.h>

namespace
{
constexpr int pictures_per_frame = 8;  // read from disk; drawing one takes several frames
}  // namespace

void PartPictures::hold(bool held)
{
   _held = held;
}

void PartPictures::prepare(const NodeLibrary& library, LogWindow& log, const std::vector<const NodeType*>& shown)
{
   if (_held)
   {
      return;
   }
   if (!_initialized)
   {
      _initialized = true;
      std::string error;
      if (!_preview.initialize(PartPreview::userFolder(), error))
      {
         log.add(LogWindow::Level::Error, "Part pictures: " + error);
      }
   }
   if (_library_revision != library.revision())
   {
      // read again from disk, except for the parts that changed
      _library_revision = library.revision();
      _preview.clear();
      _failed.clear();
      _drawing.clear();
   }
   std::vector<const NodeType*> wanted = shown;
   if (const NodeType* started = _drawing.empty() ? nullptr : library.find(_drawing))
   {
      wanted.insert(wanted.begin(), started);
   }
   _drawing.clear();
   int read = 0;
   for (const NodeType* type : wanted)
   {
      if ((_preview.texture(type->id) != 0) || _failed.contains(type->id))
      {
         continue;
      }
      const int drawn = _preview.drawnCount();
      const auto texture = _preview.poll(library, *type);
      if (texture == 0u)
      {
         _failed.insert(type->id);
         // a shape without an end, such as Half Space, has no picture and keeps its symbol
         if (!_preview.error().empty())
         {
            log.add(LogWindow::Level::Error, "Picture of " + type->name + ": " + _preview.error());
         }
      }
      if (!texture)
      {
         _drawing = type->id;
      }
      _drawing_frame = ImGui::GetFrameCount();
      if (!texture || (_preview.drawnCount() != drawn) || (++read == pictures_per_frame))
      {
         return;
      }
   }
}

unsigned int PartPictures::texture(const std::string& type_id) const
{
   return _preview.texture(type_id);
}

bool PartPictures::isBusy() const
{
   return _drawing_frame == ImGui::GetFrameCount();
}
