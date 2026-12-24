#include "gpu/glportable.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <mutex>
#include <unordered_map>

#include "gpu/gl.h"

namespace
{
constexpr GLenum GL_TEXTURE0 = 0x84C0;
constexpr GLenum GL_TEXTURE_BUFFER = 0x8C2A;
constexpr GLenum GL_TEXTURE_MAX_LEVEL = 0x813D;
constexpr GLenum GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS = 0x8B4D;
constexpr GLenum GL_COPY_READ_BUFFER = 0x8F36;
constexpr GLenum GL_COPY_WRITE_BUFFER = 0x8F37;
constexpr GLenum GL_READ_FRAMEBUFFER = 0x8CA8;
constexpr GLenum GL_DRAW_FRAMEBUFFER = 0x8CA9;
constexpr GLenum GL_READ_FRAMEBUFFER_BINDING = 0x8CAA;
constexpr GLenum GL_DRAW_FRAMEBUFFER_BINDING = 0x8CA6;
constexpr GLenum GL_SCISSOR_TEST_STATE = 0x0C11;
constexpr GLenum GL_HALF_FLOAT = 0x140B;
constexpr GLenum GL_UNSIGNED_INT = 0x1405;
constexpr GLenum GL_DEPTH_COMPONENT = 0x1902;
constexpr GLenum GL_DEPTH_STENCIL = 0x84F9;
constexpr GLenum GL_UNSIGNED_INT_24_8 = 0x84FA;
constexpr GLenum GL_R32UI = 0x8236;
constexpr GLbitfield GL_COLOR_BUFFER_BIT = 0x00004000;
constexpr GLbitfield GL_MAP_PERSISTENT_AND_COHERENT = GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;

// storage buffers are read as buffer textures from texture units after the ones the scene code uses (16 to 31 hold
// sculpted objects); one unit per binding and element type
constexpr int first_storage_unit = 32;
constexpr int storage_bindings = 8;
struct StorageElement
{
   std::string_view glsl_type;
   std::string_view sampler_type;
   std::string_view swizzle;  // turns the texel into the element
   GLenum format;
};
constexpr std::array<StorageElement, 4> storage_elements = {{
   {"float", "samplerBuffer", ".r", GL_R32F},
   {"vec4", "samplerBuffer", "", GL_RGBA32F},
   {"int", "isamplerBuffer", ".r", GL_R32I},
   {"uint", "usamplerBuffer", ".r", GL_R32UI},
}};

// OpenGL 4.1 functions the replacements are built on
#define PORTABLE_FUNCTION_LIST(X)                                                                                         \
   X(void, glGetIntegerv, (GLenum name, GLint * value))                                                                   \
   X(void, glActiveTexture, (GLenum unit))                                                                                \
   X(void, glGenTextures, (GLsizei count, GLuint * textures))                                                             \
   X(void, glBindTexture, (GLenum target, GLuint texture))                                                                \
   X(void, glTexParameteri, (GLenum target, GLenum name, GLint value))                                                    \
   X(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*))                    \
   X(void, glTexImage3D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*))           \
   X(void, glTexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*))                 \
   X(void, glTexSubImage3D, (GLenum, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void*)) \
   X(void, glGetTexImage, (GLenum target, GLint level, GLenum format, GLenum type, void* pixels))                         \
   X(void, glTexBuffer, (GLenum target, GLenum format, GLuint buffer))                                                    \
   X(void, glGenBuffers, (GLsizei count, GLuint * buffers))                                                               \
   X(void, glBindBuffer, (GLenum target, GLuint buffer))                                                                  \
   X(void, glBufferData, (GLenum target, GLsizeiptr size, const void* data, GLenum usage))                                \
   X(void, glBufferSubData, (GLenum target, GLintptr offset, GLsizeiptr size, const void* data))                          \
   X(void, glGetBufferSubData, (GLenum target, GLintptr offset, GLsizeiptr size, void* data))                             \
   X(void*, glMapBufferRange, (GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access))                     \
   X(void, glGenFramebuffers, (GLsizei count, GLuint * framebuffers))                                                     \
   X(void, glFramebufferTexture, (GLenum target, GLenum attachment, GLuint texture, GLint level))                         \
   X(void, glDrawBuffers, (GLsizei count, const GLenum* buffers))                                                         \
   X(void, glReadBuffer, (GLenum mode))                                                                                   \
   X(void, glClearBufferiv, (GLenum buffer, GLint drawbuffer, const GLint* value))                                        \
   X(void, glReadPixels, (GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void* pixels))     \
   X(void, glBlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum))               \
   X(void, glGenVertexArrays, (GLsizei count, GLuint * arrays))                                                           \
   X(void, glGenQueries, (GLsizei count, GLuint * queries))

#define PORTABLE_DECLARE_FUNCTION(return_type, name, parameters) \
   using PFN_##name = return_type(GL_LOADER_CALL*) parameters;   \
   PFN_##name name = nullptr;
PORTABLE_FUNCTION_LIST(PORTABLE_DECLARE_FUNCTION)
#undef PORTABLE_DECLARE_FUNCTION

PFN_glBindBufferBase bindBufferBase = nullptr;  // the driver's own, for uniform buffers

// the unit textures are bound to while they are edited; no shader samples from it
GLuint scratch_unit = 0;

// textures remember the target they were created for: 4.1 edits a texture through that target
std::mutex texture_mutex;
std::unordered_map<GLuint, GLenum> texture_targets;

// the buffer textures a buffer is read through as a storage buffer, one per element type. They belong to the buffer,
// so they live in the same contexts and go with it.
using StorageTextures = std::array<GLuint, storage_elements.size()>;
std::unordered_map<GLuint, StorageTextures> storage_textures;
PFN_glDeleteBuffers deleteBuffers = nullptr;  // the driver's own

GLenum targetOf(GLuint texture)
{
   std::lock_guard lock(texture_mutex);
   const auto found = texture_targets.find(texture);
   return (found != texture_targets.end()) ? found->second : GL_TEXTURE_2D;
}

GLenum bindForEditing(GLuint texture)
{
   const auto target = targetOf(texture);
   glActiveTexture(GL_TEXTURE0 + scratch_unit);
   glBindTexture(target, texture);
   return target;
}

// the pixel format and type glTexImage needs to allocate a texture of an internal format
std::pair<GLenum, GLenum> pixelFormatOf(GLenum internal_format)
{
   switch (internal_format)
   {
      case GL_RGBA16F:
         return {GL_RGBA, GL_HALF_FLOAT};
      case GL_RGBA32F:
         return {GL_RGBA, GL_FLOAT};
      case GL_R16F:
      case GL_R32F:
         return {GL_RED, GL_FLOAT};
      case GL_R32I:
         return {GL_RED_INTEGER, GL_INT};
      case GL_DEPTH_COMPONENT32F:
         return {GL_DEPTH_COMPONENT, GL_FLOAT};
      case GL_DEPTH24_STENCIL8:
         return {GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8};
      default:
         return {GL_RGBA, GL_UNSIGNED_BYTE};
   }
}

// keeps a framebuffer binding and puts it back when done
class FramebufferBinding
{
public:
   FramebufferBinding(GLenum target, GLenum query) : _target(target)
   {
      glGetIntegerv(query, &_previous);
   }
   ~FramebufferBinding()
   {
      glBindFramebuffer(_target, static_cast<GLuint>(_previous));
   }
   FramebufferBinding(const FramebufferBinding&) = delete;
   FramebufferBinding& operator=(const FramebufferBinding&) = delete;

private:
   GLenum _target;
   GLint _previous = 0;
};

GLenum GL_LOADER_CALL getGraphicsResetStatus()
{
   return GL_NO_ERROR;
}

void GL_LOADER_CALL createVertexArrays(GLsizei count, GLuint* arrays)
{
   glGenVertexArrays(count, arrays);
}

void GL_LOADER_CALL createQueries(GLenum, GLsizei count, GLuint* queries)
{
   glGenQueries(count, queries);
}

StorageTextures createStorageTextures()
{
   StorageTextures textures = {};
   glGenTextures(static_cast<GLsizei>(textures.size()), textures.data());
   glActiveTexture(GL_TEXTURE0 + scratch_unit);
   for (const auto texture : textures)
   {
      glBindTexture(GL_TEXTURE_BUFFER, texture);
   }
   glBindTexture(GL_TEXTURE_BUFFER, 0);
   return textures;
}

void GL_LOADER_CALL createBuffers(GLsizei count, GLuint* buffers)
{
   glGenBuffers(count, buffers);
   std::lock_guard lock(texture_mutex);
   for (GLsizei i = 0; i < count; ++i)
   {
      // a generated name becomes a buffer when it is first bound
      glBindBuffer(GL_COPY_WRITE_BUFFER, buffers[i]);
      // a name of a buffer gone with an earlier context can come back; its old textures went with that context
      storage_textures[buffers[i]] = createStorageTextures();
   }
   glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
}

void GL_LOADER_CALL deleteBuffersAndTextures(GLsizei count, const GLuint* buffers)
{
   {
      std::lock_guard lock(texture_mutex);
      for (GLsizei i = 0; i < count; ++i)
      {
         if (const auto found = storage_textures.find(buffers[i]); found != storage_textures.end())
         {
            glDeleteTextures(static_cast<GLsizei>(found->second.size()), found->second.data());
            storage_textures.erase(found);
         }
      }
   }
   deleteBuffers(count, buffers);
}

void GL_LOADER_CALL namedBufferData(GLuint buffer, GLsizeiptr size, const void* data, GLenum usage)
{
   glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
   glBufferData(GL_COPY_WRITE_BUFFER, size, data, usage);
}

void GL_LOADER_CALL namedBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr size, const void* data)
{
   glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
   glBufferSubData(GL_COPY_WRITE_BUFFER, offset, size, data);
}

void GL_LOADER_CALL getNamedBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr size, void* data)
{
   glBindBuffer(GL_COPY_READ_BUFFER, buffer);
   glGetBufferSubData(GL_COPY_READ_BUFFER, offset, size, data);
}

void GL_LOADER_CALL namedBufferStorage(GLuint buffer, GLsizeiptr size, const void* data, GLbitfield flags)
{
   namedBufferData(buffer, size, data, ((flags & GL_MAP_READ_BIT) != 0) ? GL_DYNAMIC_READ : GL_DYNAMIC_DRAW);
}

void* GL_LOADER_CALL mapNamedBufferRange(GLuint buffer, GLintptr offset, GLsizeiptr length, GLbitfield access)
{
   glBindBuffer(GL_COPY_WRITE_BUFFER, buffer);
   return glMapBufferRange(GL_COPY_WRITE_BUFFER, offset, length, access & ~GL_MAP_PERSISTENT_AND_COHERENT);
}

void GL_LOADER_CALL bindBufferBaseOrStorage(GLenum target, GLuint index, GLuint buffer)
{
   if (target != GL_SHADER_STORAGE_BUFFER)
   {
      bindBufferBase(target, index, buffer);
      return;
   }
   if (index >= storage_bindings)
   {
      return;
   }
   StorageTextures textures = {};
   if (buffer != 0)
   {
      std::lock_guard lock(texture_mutex);
      auto found = storage_textures.find(buffer);
      if (found == storage_textures.end())
      {
         found = storage_textures.emplace(buffer, createStorageTextures()).first;
      }
      textures = found->second;
   }
   for (std::size_t element = 0; element < textures.size(); ++element)
   {
      glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(first_storage_unit + static_cast<int>(index * textures.size() + element)));
      glBindTexture(GL_TEXTURE_BUFFER, textures[element]);
      if (buffer != 0)
      {
         // attached on every bind: the buffer may have had no storage before
         glTexBuffer(GL_TEXTURE_BUFFER, storage_elements[element].format, buffer);
      }
   }
}

void GL_LOADER_CALL createTextures(GLenum target, GLsizei count, GLuint* textures)
{
   glGenTextures(count, textures);
   glActiveTexture(GL_TEXTURE0 + scratch_unit);
   std::lock_guard lock(texture_mutex);
   for (GLsizei i = 0; i < count; ++i)
   {
      glBindTexture(target, textures[i]);
      texture_targets[textures[i]] = target;
   }
}

void GL_LOADER_CALL textureStorage2D(GLuint texture, GLsizei levels, GLenum format, GLsizei width, GLsizei height)
{
   const auto target = bindForEditing(texture);
   const auto [pixel_format, type] = pixelFormatOf(format);
   for (GLsizei level = 0; level < levels; ++level)
   {
      glTexImage2D(
         target,
         level,
         static_cast<GLint>(format),
         std::max(1, width >> level),
         std::max(1, height >> level),
         0,
         pixel_format,
         type,
         nullptr
      );
   }
   glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, levels - 1);
}

void GL_LOADER_CALL textureStorage3D(GLuint texture, GLsizei levels, GLenum format, GLsizei width, GLsizei height, GLsizei depth)
{
   const auto target = bindForEditing(texture);
   const auto [pixel_format, type] = pixelFormatOf(format);
   for (GLsizei level = 0; level < levels; ++level)
   {
      glTexImage3D(
         target,
         level,
         static_cast<GLint>(format),
         std::max(1, width >> level),
         std::max(1, height >> level),
         std::max(1, depth >> level),
         0,
         pixel_format,
         type,
         nullptr
      );
   }
   glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, levels - 1);
}

void GL_LOADER_CALL textureSubImage2D(
   GLuint texture,
   GLint level,
   GLint x,
   GLint y,
   GLsizei width,
   GLsizei height,
   GLenum format,
   GLenum type,
   const void* pixels
)
{
   glTexSubImage2D(bindForEditing(texture), level, x, y, width, height, format, type, pixels);
}

void GL_LOADER_CALL textureSubImage3D(
   GLuint texture,
   GLint level,
   GLint x,
   GLint y,
   GLint z,
   GLsizei width,
   GLsizei height,
   GLsizei depth,
   GLenum format,
   GLenum type,
   const void* pixels
)
{
   glTexSubImage3D(bindForEditing(texture), level, x, y, z, width, height, depth, format, type, pixels);
}

void GL_LOADER_CALL textureParameteri(GLuint texture, GLenum name, GLint value)
{
   glTexParameteri(bindForEditing(texture), name, value);
}

void GL_LOADER_CALL bindTextureUnit(GLuint unit, GLuint texture)
{
   glActiveTexture(GL_TEXTURE0 + unit);
   if (texture != 0)
   {
      glBindTexture(targetOf(texture), texture);
      return;
   }
   glBindTexture(GL_TEXTURE_2D, 0);
   glBindTexture(GL_TEXTURE_3D, 0);
}

void GL_LOADER_CALL getTextureImage(GLuint texture, GLint level, GLenum format, GLenum type, GLsizei, void* pixels)
{
   glGetTexImage(bindForEditing(texture), level, format, type, pixels);
}

// reads a rectangle of a 2D texture through a framebuffer
void GL_LOADER_CALL getTextureSubImage(
   GLuint texture,
   GLint level,
   GLint x,
   GLint y,
   GLint,
   GLsizei width,
   GLsizei height,
   GLsizei,
   GLenum format,
   GLenum type,
   GLsizei,
   void* pixels
)
{
   FramebufferBinding keep(GL_READ_FRAMEBUFFER, GL_READ_FRAMEBUFFER_BINDING);
   GLuint framebuffer = 0;
   glGenFramebuffers(1, &framebuffer);
   glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
   glFramebufferTexture(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, texture, level);
   glReadBuffer(GL_COLOR_ATTACHMENT0);
   glReadPixels(x, y, width, height, format, type, pixels);
   glDeleteFramebuffers(1, &framebuffer);
}

// copies a rectangle between 2D colour textures by blitting between two framebuffers
void GL_LOADER_CALL copyImageSubData(
   GLuint source,
   GLenum,
   GLint source_level,
   GLint source_x,
   GLint source_y,
   GLint,
   GLuint destination,
   GLenum,
   GLint destination_level,
   GLint destination_x,
   GLint destination_y,
   GLint,
   GLsizei width,
   GLsizei height,
   GLsizei
)
{
   FramebufferBinding keep_read(GL_READ_FRAMEBUFFER, GL_READ_FRAMEBUFFER_BINDING);
   FramebufferBinding keep_draw(GL_DRAW_FRAMEBUFFER, GL_DRAW_FRAMEBUFFER_BINDING);
   GLint scissor = 0;
   glGetIntegerv(GL_SCISSOR_TEST_STATE, &scissor);
   glDisable(GL_SCISSOR_TEST);

   std::array<GLuint, 2> framebuffers = {};
   glGenFramebuffers(2, framebuffers.data());
   glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffers[0]);
   glFramebufferTexture(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, source, source_level);
   glReadBuffer(GL_COLOR_ATTACHMENT0);
   glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffers[1]);
   glFramebufferTexture(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, destination, destination_level);
   const GLenum attachment = GL_COLOR_ATTACHMENT0;
   glDrawBuffers(1, &attachment);
   glBlitFramebuffer(
      source_x,
      source_y,
      source_x + width,
      source_y + height,
      destination_x,
      destination_y,
      destination_x + width,
      destination_y + height,
      GL_COLOR_BUFFER_BIT,
      GL_NEAREST
   );
   glDeleteFramebuffers(2, framebuffers.data());
   if (scissor != 0)
   {
      glEnable(GL_SCISSOR_TEST);
   }
}

void GL_LOADER_CALL createFramebuffers(GLsizei count, GLuint* framebuffers)
{
   FramebufferBinding keep(GL_READ_FRAMEBUFFER, GL_READ_FRAMEBUFFER_BINDING);
   glGenFramebuffers(count, framebuffers);
   for (GLsizei i = 0; i < count; ++i)
   {
      glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffers[i]);
   }
}

void GL_LOADER_CALL namedFramebufferTexture(GLuint framebuffer, GLenum attachment, GLuint texture, GLint level)
{
   FramebufferBinding keep(GL_READ_FRAMEBUFFER, GL_READ_FRAMEBUFFER_BINDING);
   glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
   glFramebufferTexture(GL_READ_FRAMEBUFFER, attachment, texture, level);
}

void GL_LOADER_CALL namedFramebufferDrawBuffers(GLuint framebuffer, GLsizei count, const GLenum* buffers)
{
   FramebufferBinding keep(GL_DRAW_FRAMEBUFFER, GL_DRAW_FRAMEBUFFER_BINDING);
   glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
   glDrawBuffers(count, buffers);
}

void GL_LOADER_CALL clearNamedFramebufferiv(GLuint framebuffer, GLenum buffer, GLint drawbuffer, const GLint* value)
{
   FramebufferBinding keep(GL_DRAW_FRAMEBUFFER, GL_DRAW_FRAMEBUFFER_BINDING);
   glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
   glClearBufferiv(buffer, drawbuffer, value);
}

// compute shaders never build on 4.1 (ProgramBuild::startCompute), so their dispatches have nothing to run
void GL_LOADER_CALL dispatchCompute(GLuint, GLuint, GLuint)
{
}

void GL_LOADER_CALL memoryBarrier(GLbitfield)
{
}

void GL_LOADER_CALL bindImageTexture(GLuint, GLuint, GLint, GLboolean, GLint, GLenum, GLenum)
{
}

// --- GLSL ---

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
   unit = glportable::storageTextureUnit(binding, type);
   if ((unit < 0) || name.empty())
   {
      return 0;
   }
   auto end = skipSpace(text, close + 1);
   if ((end >= text.size()) || (text[end] != ';'))
   {
      return 0;
   }
   for (const auto& element : storage_elements)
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
      result += "texelFetch(" + hit->sampler + ", int(" + rewriteIndexing(text.substr(open + 1, close - open - 1), arrays) + "))";
      result += hit->swizzle;
      at = close + 1;
   }
   return result;
}
}  // namespace

namespace glportable
{
bool install(std::string& missing)
{
   missing.clear();
#define PORTABLE_LOAD_FUNCTION(return_type, name, parameters)      \
   name = reinterpret_cast<PFN_##name>(glfwGetProcAddress(#name)); \
   if (name == nullptr)                                            \
   {                                                               \
      missing += missing.empty() ? #name : ", " #name;             \
   }
   PORTABLE_FUNCTION_LIST(PORTABLE_LOAD_FUNCTION)
#undef PORTABLE_LOAD_FUNCTION
   if (!missing.empty())
   {
      return false;
   }

   GLint units = 0;
   glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &units);
   scratch_unit = static_cast<GLuint>(std::max(units, 1) - 1);
   bindBufferBase = reinterpret_cast<PFN_glBindBufferBase>(glfwGetProcAddress("glBindBufferBase"));

   ::glGetGraphicsResetStatus = getGraphicsResetStatus;
   ::glCreateVertexArrays = createVertexArrays;
   ::glCreateQueries = createQueries;
   ::glCreateBuffers = createBuffers;
   deleteBuffers = ::glDeleteBuffers;
   ::glDeleteBuffers = deleteBuffersAndTextures;
   ::glNamedBufferData = namedBufferData;
   ::glNamedBufferSubData = namedBufferSubData;
   ::glGetNamedBufferSubData = getNamedBufferSubData;
   ::glNamedBufferStorage = namedBufferStorage;
   ::glMapNamedBufferRange = mapNamedBufferRange;
   ::glBindBufferBase = bindBufferBaseOrStorage;
   ::glCreateTextures = createTextures;
   ::glTextureSubImage2D = textureSubImage2D;
   ::glTextureStorage2D = textureStorage2D;
   ::glTextureParameteri = textureParameteri;
   ::glTextureStorage3D = textureStorage3D;
   ::glTextureSubImage3D = textureSubImage3D;
   ::glBindImageTexture = bindImageTexture;
   ::glBindTextureUnit = bindTextureUnit;
   ::glGetTextureImage = getTextureImage;
   ::glGetTextureSubImage = getTextureSubImage;
   ::glCopyImageSubData = copyImageSubData;
   ::glCreateFramebuffers = createFramebuffers;
   ::glNamedFramebufferTexture = namedFramebufferTexture;
   ::glNamedFramebufferDrawBuffers = namedFramebufferDrawBuffers;
   ::glClearNamedFramebufferiv = clearNamedFramebufferiv;
   ::glDispatchCompute = dispatchCompute;
   ::glMemoryBarrier = memoryBarrier;
   return (bindBufferBase != nullptr) && (deleteBuffers != nullptr);
}

void capturePoints(unsigned int program, unsigned int buffer, std::ptrdiff_t offset, std::ptrdiff_t size, int count)
{
   // a draw needs a vertex array, even one without attributes; vertex arrays are not shared between contexts
   GLuint vertex_array = 0;
   glGenVertexArrays(1, &vertex_array);
   glBindVertexArray(vertex_array);
   glUseProgram(program);
   glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, 0, buffer, offset, size);
   glEnable(GL_RASTERIZER_DISCARD);
   glBeginTransformFeedback(GL_POINTS);
   glDrawArrays(GL_POINTS, 0, count);
   glEndTransformFeedback();
   glDisable(GL_RASTERIZER_DISCARD);
   glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, 0, 0);
   glUseProgram(0);
   glBindVertexArray(0);
   glDeleteVertexArrays(1, &vertex_array);
}

int storageTextureUnit(int binding, std::string_view element_type)
{
   if ((binding < 0) || (binding >= storage_bindings))
   {
      return -1;
   }
   for (std::size_t element = 0; element < storage_elements.size(); ++element)
   {
      if (storage_elements[element].glsl_type == element_type)
      {
         return first_storage_unit + binding * static_cast<int>(storage_elements.size()) + static_cast<int>(element);
      }
   }
   return -1;
}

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
      text += "#version 410 core\n#define ISOFORM_GL41 1\n#line 2\n";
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
   return result;
}
}  // namespace glportable
