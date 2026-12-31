#include "core/shaderform.h"

#include <optional>

namespace
{
constexpr std::string_view export_only = "#ifdef SHADERTOY_EXPORT";
constexpr std::string_view isoform_only = "#ifndef SHADERTOY_EXPORT";

std::string_view withoutLineEnd(std::string_view line)
{
   const auto last = line.find_last_not_of("\r\n");
   return (last == std::string_view::npos) ? std::string_view() : line.substr(0, last + 1);
}
}  // namespace

std::string shaderForm(std::string_view text, ShaderForm form)
{
   std::string kept;
   std::optional<ShaderForm> section;  // the form that the lines belong to
   int depth = 0;                      // of other conditions inside a section
   for (std::size_t start = 0; start < text.size();)
   {
      const auto end = text.find('\n', start);
      const auto line = text.substr(start, (end == std::string_view::npos) ? end : (end - start + 1));
      start += line.size();
      const auto words = withoutLineEnd(line);
      if (!section)
      {
         if ((words == export_only) || (words == isoform_only))
         {
            section = (words == export_only) ? ShaderForm::Shadertoy : ShaderForm::Isoform;
            continue;
         }
      }
      else if (words.starts_with("#if"))
      {
         ++depth;
      }
      else if ((depth == 0) && (words == "#else"))
      {
         section = (*section == ShaderForm::Shadertoy) ? ShaderForm::Isoform : ShaderForm::Shadertoy;
         continue;
      }
      else if (words == "#endif")
      {
         if (depth == 0)
         {
            section.reset();
            continue;
         }
         --depth;
      }
      if (!section || (*section == form))
      {
         kept += line;
      }
   }
   return kept;
}
