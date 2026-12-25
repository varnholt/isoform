#include "gpu/glsl410.h"

#include <cctype>
#include <string>
#include <vector>

#include "gpu/glportable.h"
#include "gpu/storagelayout.h"

namespace glportable
{
namespace
{
bool isIdentifierCharacter(char c)
{
   return (std::isalnum(static_cast<unsigned char>(c)) != 0) || (c == '_');
}

std::size_t skipSpace(std::string_view text, std::size_t at)
{
   while ((at < text.size()) && (std::isspace(static_cast<unsigned char>(text[at])) != 0))
   {
      ++at;
   }
   return at;
}

// reads an identifier at a position, empty when there is none
std::string_view identifierAt(std::string_view text, std::size_t at)
{
   auto end = at;
   while ((end < text.size()) && isIdentifierCharacter(text[end]))
   {
      ++end;
   }
   return text.substr(at, end - at);
}

// true when the word at a position stands alone, not as part of a longer identifier or a member
bool isWordAt(std::string_view text, std::size_t at, std::string_view word)
{
   if (text.substr(at, word.size()) != word)
   {
      return false;
   }
   const bool starts = (at == 0) || (!isIdentifierCharacter(text[at - 1]) && (text[at - 1] != '.'));
   const bool ends = (at + word.size() >= text.size()) || !isIdentifierCharacter(text[at + word.size()]);
   return starts && ends;
}

std::string_view trimmed(std::string_view text)
{
   const auto first = text.find_first_not_of(" \t\r\n");
   if (first == std::string_view::npos)
   {
      return {};
   }
   const auto last = text.find_last_not_of(" \t\r\n");
   return text.substr(first, last - first + 1);
}

// a parsed layout(...) qualifier list
struct LayoutQualifiers
{
   std::vector<std::string> kept;  // the qualifiers 4.10 accepts
   int binding = -1;
   bool std430 = false;
};

LayoutQualifiers parseQualifiers(std::string_view list)
{
   LayoutQualifiers result;
   std::size_t start = 0;
   while (start <= list.size())
   {
      auto end = list.find(',', start);
      if (end == std::string_view::npos)
      {
         end = list.size();
      }
      const auto qualifier = trimmed(list.substr(start, end - start));
      const auto name = trimmed(qualifier.substr(0, qualifier.find('=')));
      if ((name == "binding") || (name == "location"))
      {
         if (name == "binding")
         {
            result.binding = std::stoi(std::string(trimmed(qualifier.substr(qualifier.find('=') + 1))));
         }
      }
      else if (!qualifier.empty())
      {
         result.std430 = result.std430 || (qualifier == "std430");
         result.kept.emplace_back(qualifier);
      }
      start = end + 1;
   }
   return result;
}

std::string layoutText(const std::vector<std::string>& qualifiers)
{
   if (qualifiers.empty())
   {
      return {};
   }
   std::string text = "layout(";
   for (std::size_t i = 0; i < qualifiers.size(); ++i)
   {
      text += (i == 0) ? "" : ", ";
      text += qualifiers[i];
   }
   return text + ") ";
}

// a read-only storage buffer turned into a buffer texture
struct StorageArray
{
   std::string name;
   std::string sampler;
   std::string_view swizzle;
};

// tries to read `readonly buffer Block { type name[]; };` at a position; returns the end of the declaration, or 0
std::size_t parseStorageArray(std::string_view text, std::size_t at, int binding, StorageArray& array, std::string& declaration, int& unit)
{
   at = skipSpace(text, at);
   if (!isWordAt(text, at, "readonly"))
   {
      return 0;
   }
   at = skipSpace(text, at + 8);
   if (!isWordAt(text, at, "buffer"))
   {
      return 0;
   }
   at = skipSpace(text, at + 6);
   at = skipSpace(text, at + identifierAt(text, at).size());
   if ((at >= text.size()) || (text[at] != '{'))
   {
      return 0;
   }
   const auto close = text.find('}', at);
   if (close == std::string_view::npos)
   {
      return 0;
   }
   const auto member = trimmed(text.substr(at + 1, close - at - 1));
   const auto space = member.find_first_of(" \t\r\n");
   if ((space == std::string_view::npos) || !member.ends_with("[];"))
   {
      return 0;
   }
   const auto type = member.substr(0, space);
   const auto name = trimmed(member.substr(space, member.size() - space - 3));
   unit = storageTextureUnit(binding, type);
   if ((unit < 0) || name.empty())
   {
      return 0;
   }
   auto end = skipSpace(text, close + 1);
   if ((end >= text.size()) || (text[end] != ';'))
   {
      return 0;
   }
   for (const auto& element : storage_element_types)
   {
      if (element.glsl_type == type)
      {
         array.name = std::string(name);
         array.sampler = array.name + "_storage";
         array.swizzle = element.swizzle;
         declaration = "uniform " + std::string(element.sampler_type) + " " + array.sampler + ";";
      }
   }
   return end + 1;
}

// finds the bracket that closes the one at a position
std::size_t matchingBracket(std::string_view text, std::size_t open)
{
   int depth = 0;
   for (auto at = open; at < text.size(); ++at)
   {
      depth += (text[at] == '[') ? 1 : (text[at] == ']') ? -1 : 0;
      if (depth == 0)
      {
         return at;
      }
   }
   return std::string_view::npos;
}

// rewrites name[index] of the storage arrays to texelFetch(name_storage, int(index))
std::string rewriteIndexing(std::string_view text, const std::vector<StorageArray>& arrays)
{
   std::string result;
   result.reserve(text.size());
   std::size_t at = 0;
   while (at < text.size())
   {
      const StorageArray* hit = nullptr;
      if (isIdentifierCharacter(text[at]) && ((at == 0) || (!isIdentifierCharacter(text[at - 1]) && (text[at - 1] != '.'))))
      {
         const auto word = identifierAt(text, at);
         for (const auto& array : arrays)
         {
            if ((word == array.name) && (skipSpace(text, at + word.size()) < text.size()) &&
                (text[skipSpace(text, at + word.size())] == '['))
            {
               hit = &array;
            }
         }
         if (!hit)
         {
            result += word;
            at += word.size();
            continue;
         }
      }
      if (!hit)
      {
         result += text[at++];
         continue;
      }
      const auto open = skipSpace(text, at + hit->name.size());
      const auto close = matchingBracket(text, open);
      if (close == std::string_view::npos)
      {
         result += text.substr(at);
         break;
      }
#ifdef __EMSCRIPTEN__
      result += "texelFetch(" + hit->sampler + ", isoform_storage_texel(int(" +
                rewriteIndexing(text.substr(open + 1, close - open - 1), arrays) + ")), 0)";
#else
      result += "texelFetch(" + hit->sampler + ", int(" + rewriteIndexing(text.substr(open + 1, close - open - 1), arrays) + "))";
#endif
      result += hit->swizzle;
      at = close + 1;
   }
   return result;
}
}  // namespace

Glsl410 toGlsl410(std::string_view source)
{
   Glsl410 result;
   std::vector<StorageArray> arrays;
   std::string text;
   text.reserve(source.size());

   std::size_t at = 0;
   // the #version line
   const auto version = source.find("#version");
   if (version != std::string_view::npos)
   {
      text += source.substr(0, version);
      const auto line_end = source.find('\n', version);
#ifdef __EMSCRIPTEN__
      // GLSL ES 3.00 for WebGL 2: every type needs a precision, and storage arrays are read from 2D textures
      text +=
         "#version 300 es\n#define ISOFORM_GL41 1\n#define ISOFORM_WEBGL 1\n"
         "precision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp sampler3D;\n"
         "precision highp isampler2D;\nprecision highp usampler2D;\nprecision highp isampler3D;\n"
         "precision highp sampler2DArray;\n"
         "ivec2 isoform_storage_texel(int i) { return ivec2(i & " +
         std::to_string(storage_row_texels - 1) + ", i >> " + std::to_string(storage_row_shift) + "); }\n#line 2\n";
#else
      text += "#version 410 core\n#define ISOFORM_GL41 1\n#line 2\n";
#endif
      at = (line_end == std::string_view::npos) ? source.size() : line_end + 1;
   }

   while (at < source.size())
   {
      const auto found = source.find("layout", at);
      if (found == std::string_view::npos)
      {
         text += source.substr(at);
         break;
      }
      text += source.substr(at, found - at);
      at = found;
      const auto open = skipSpace(source, found + 6);
      if (!isWordAt(source, found, "layout") || (open >= source.size()) || (source[open] != '('))
      {
         text += source.substr(found, 6);
         at = found + 6;
         continue;
      }
      const auto close = source.find(')', open);
      if (close == std::string_view::npos)
      {
         break;
      }
      auto qualifiers = parseQualifiers(source.substr(open + 1, close - open - 1));
      const auto after = skipSpace(source, close + 1);

      if (qualifiers.std430)
      {
         StorageArray array;
         std::string declaration;
         int unit = -1;
         if (const auto end = parseStorageArray(source, after, qualifiers.binding, array, declaration, unit))
         {
            text += declaration;
            result.sampler_units.emplace_back(array.sampler, unit);
            arrays.push_back(std::move(array));
            at = end;
            continue;
         }
      }
      if (isWordAt(source, after, "uniform") && (qualifiers.binding >= 0))
      {
         const auto type_at = skipSpace(source, after + 7);
         const auto type = identifierAt(source, type_at);
         const auto next = skipSpace(source, type_at + type.size());
         if ((next < source.size()) && (source[next] == '{'))
         {
            result.block_bindings.emplace_back(std::string(type), qualifiers.binding);
         }
         else
         {
            result.sampler_units.emplace_back(std::string(identifierAt(source, next)), qualifiers.binding);
         }
      }
      // binding and location only leave when 4.10 can do without them: on uniforms; others are left to fail
      if (isWordAt(source, after, "uniform"))
      {
         text += layoutText(qualifiers.kept);
         at = after;
      }
      else
      {
         text += source.substr(found, close + 1 - found);
         at = close + 1;
      }
   }
   result.source = arrays.empty() ? std::move(text) : rewriteIndexing(text, arrays);
#ifdef __EMSCRIPTEN__
   // GLSL ES 3.00 interpolates everything with perspective
   for (auto found = result.source.find("noperspective "); found != std::string::npos; found = result.source.find("noperspective ", found))
   {
      result.source.erase(found, 14);
   }
#endif
   return result;
}
}  // namespace glportable
