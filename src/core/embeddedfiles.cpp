#include "core/embeddedfiles.h"

// Layout of the table that cmake/embed_text_files.cmake generates; it must match the generated file.
struct EmbeddedFileEntry
{
   const char* path;
   const unsigned char* bytes;
   std::size_t size;
};

extern const EmbeddedFileEntry embeddedFileTable[];

const std::vector<EmbeddedFile>& embeddedFiles()
{
   static const std::vector<EmbeddedFile> files = []
   {
      std::vector<EmbeddedFile> result;
      for (auto entry = embeddedFileTable; entry->path != nullptr; ++entry)
      {
         result.push_back({entry->path, std::string_view(reinterpret_cast<const char*>(entry->bytes), entry->size)});
      }
      return result;
   }();
   return files;
}

std::string embeddedText(std::string_view path, ShaderForm form)
{
   for (const auto& file : embeddedFiles())
   {
      if (file.path == path)
      {
         return shaderForm(file.text, form);
      }
   }
   return {};
}
