#ifndef GL_H
#define GL_H

#include <cstddef>
#include <string>

// A small OpenGL 4.5 core loader: only the types, constants and functions the renderer uses.
// Do not include a system GL header in the same file; the names are the standard ones.

using GLenum = unsigned int;
using GLboolean = unsigned char;
using GLbitfield = unsigned int;
using GLint = int;
using GLuint = unsigned int;
using GLsizei = int;
using GLfloat = float;
using GLchar = char;
using GLubyte = unsigned char;
using GLsizeiptr = std::ptrdiff_t;
using GLintptr = std::ptrdiff_t;
using GLuint64 = unsigned long long;
struct GLsyncObject;  // opaque to the application
using GLsync = GLsyncObject*;

// GL entry points use stdcall on 32-bit Windows; everywhere else the default convention is right
#if defined(_WIN32) && !defined(_WIN64)
#define GL_LOADER_CALL __stdcall
#else
#define GL_LOADER_CALL
#endif

constexpr GLboolean GL_FALSE = 0;
constexpr GLboolean GL_TRUE = 1;

constexpr GLenum GL_POINTS = 0x0000;
constexpr GLenum GL_TRIANGLES = 0x0004;
constexpr GLenum GL_RASTERIZER_DISCARD = 0x8C89;
constexpr GLenum GL_TRANSFORM_FEEDBACK_BUFFER = 0x8C8E;
constexpr GLenum GL_INTERLEAVED_ATTRIBS = 0x8C8C;
constexpr GLenum GL_UNSIGNED_BYTE = 0x1401;
constexpr GLenum GL_FLOAT = 0x1406;
constexpr GLenum GL_RGBA = 0x1908;
constexpr GLenum GL_SRGB8_ALPHA8 = 0x8C43;
constexpr GLenum GL_RGBA8 = 0x8058;
constexpr GLenum GL_RGBA32F = 0x8814;
constexpr GLenum GL_RGBA16F = 0x881A;
constexpr GLenum GL_CONSTANT_ALPHA = 0x8003;
constexpr GLenum GL_ONE_MINUS_CONSTANT_ALPHA = 0x8004;
constexpr GLenum GL_VENDOR = 0x1F00;
constexpr GLenum GL_RENDERER = 0x1F01;
constexpr GLenum GL_VERSION = 0x1F02;
constexpr GLenum GL_TEXTURE_2D = 0x0DE1;
constexpr GLenum GL_TEXTURE_MIN_FILTER = 0x2801;
constexpr GLenum GL_TEXTURE_MAG_FILTER = 0x2800;
constexpr GLenum GL_TEXTURE_WRAP_S = 0x2802;
constexpr GLenum GL_TEXTURE_WRAP_T = 0x2803;
constexpr GLenum GL_NEAREST = 0x2600;
constexpr GLenum GL_LINEAR = 0x2601;
constexpr GLenum GL_CLAMP_TO_EDGE = 0x812F;
constexpr GLenum GL_PACK_ALIGNMENT = 0x0D05;
constexpr GLenum GL_DEPTH_ATTACHMENT = 0x8D00;
constexpr GLenum GL_DEPTH_COMPONENT32F = 0x8CAC;
constexpr GLenum GL_DEPTH = 0x1801;
constexpr GLenum GL_LESS = 0x0201;
constexpr GLenum GL_EQUAL = 0x0202;
constexpr GLenum GL_DEPTH_TEST = 0x0B71;
constexpr GLenum GL_NONE = 0;
constexpr GLenum GL_TIME_ELAPSED = 0x88BF;
constexpr GLenum GL_QUERY_RESULT = 0x8866;
constexpr GLenum GL_QUERY_RESULT_AVAILABLE = 0x8867;
constexpr GLenum GL_ZERO = 0;
constexpr GLenum GL_ALWAYS = 0x0207;
constexpr GLenum GL_KEEP = 0x1E00;
constexpr GLenum GL_REPLACE = 0x1E01;
constexpr GLenum GL_STENCIL = 0x1802;
constexpr GLenum GL_STENCIL_TEST = 0x0B90;
constexpr GLenum GL_DEPTH24_STENCIL8 = 0x88F0;
constexpr GLenum GL_DEPTH_STENCIL_ATTACHMENT = 0x821A;
constexpr GLenum GL_NO_ERROR = 0;
constexpr GLenum GL_BLEND = 0x0BE2;
constexpr GLenum GL_ONE = 1;
constexpr GLenum GL_SCISSOR_TEST = 0x0C11;
constexpr GLenum GL_CULL_FACE = 0x0B44;
constexpr GLenum GL_FRAGMENT_SHADER = 0x8B30;
constexpr GLenum GL_VERTEX_SHADER = 0x8B31;
constexpr GLenum GL_COMPUTE_SHADER = 0x91B9;
constexpr GLenum GL_COMPILE_STATUS = 0x8B81;
constexpr GLenum GL_LINK_STATUS = 0x8B82;
constexpr GLenum GL_INFO_LOG_LENGTH = 0x8B84;
constexpr GLenum GL_COMPLETION_STATUS_KHR = 0x91B1;
constexpr GLenum GL_PROGRAM_BINARY_RETRIEVABLE_HINT = 0x8257;
constexpr GLenum GL_PROGRAM_BINARY_LENGTH = 0x8741;
constexpr GLenum GL_NUM_PROGRAM_BINARY_FORMATS = 0x87FE;
constexpr GLenum GL_FRAMEBUFFER = 0x8D40;
constexpr GLenum GL_COLOR_ATTACHMENT0 = 0x8CE0;
constexpr GLenum GL_COLOR_ATTACHMENT1 = 0x8CE1;
constexpr GLenum GL_SHADER_STORAGE_BUFFER = 0x90D2;
constexpr GLenum GL_DYNAMIC_DRAW = 0x88E8;
constexpr GLenum GL_DYNAMIC_READ = 0x88E9;
constexpr GLenum GL_DYNAMIC_COPY = 0x88EA;
constexpr GLbitfield GL_BUFFER_UPDATE_BARRIER_BIT = 0x00000200;
constexpr GLbitfield GL_TEXTURE_FETCH_BARRIER_BIT = 0x00000008;
constexpr GLbitfield GL_SHADER_IMAGE_ACCESS_BARRIER_BIT = 0x00000020;
constexpr GLenum GL_TEXTURE_3D = 0x806F;
constexpr GLenum GL_TEXTURE_WRAP_R = 0x8072;
constexpr GLenum GL_RED = 0x1903;
constexpr GLenum GL_RED_INTEGER = 0x8D94;
constexpr GLenum GL_INT = 0x1404;
constexpr GLenum GL_R16F = 0x822D;
constexpr GLenum GL_R32F = 0x822E;
constexpr GLenum GL_R32I = 0x8235;
constexpr GLenum GL_R32UI = 0x8236;
constexpr GLenum GL_DEPTH_STENCIL_TEXTURE_MODE = 0x90EA;
constexpr GLenum GL_STENCIL_INDEX = 0x1901;
constexpr GLenum GL_UNSIGNED_INT = 0x1405;
constexpr GLenum GL_WRITE_ONLY = 0x88B9;
constexpr GLenum GL_UNIFORM_BUFFER = 0x8A11;
constexpr GLuint GL_INVALID_INDEX = 0xFFFFFFFF;
constexpr GLenum GL_SYNC_GPU_COMMANDS_COMPLETE = 0x9117;
constexpr GLenum GL_ALREADY_SIGNALED = 0x911A;
constexpr GLenum GL_CONDITION_SATISFIED = 0x911C;
constexpr GLenum GL_WAIT_FAILED = 0x911D;
constexpr GLbitfield GL_SYNC_FLUSH_COMMANDS_BIT = 0x00000001;
constexpr GLbitfield GL_SHADER_STORAGE_BARRIER_BIT = 0x00002000;
constexpr GLbitfield GL_MAP_READ_BIT = 0x0001;
constexpr GLbitfield GL_MAP_WRITE_BIT = 0x0002;
constexpr GLbitfield GL_MAP_PERSISTENT_BIT = 0x0040;
constexpr GLbitfield GL_MAP_COHERENT_BIT = 0x0080;

// Every function the renderer uses: return type, name, parameter list.
#define GL_FUNCTION_LIST(X)                                                                                                              \
   X(const GLubyte*, glGetString, (GLenum name))                                                                                         \
   X(GLenum, glGetGraphicsResetStatus, ())                                                                                               \
   X(void, glFlush, ())                                                                                                                  \
   X(void, glFinish, ())                                                                                                                 \
   X(void, glScissor, (GLint x, GLint y, GLsizei width, GLsizei height))                                                                 \
   X(void, glDisable, (GLenum cap))                                                                                                      \
   X(void, glEnablei, (GLenum cap, GLuint index))                                                                                        \
   X(void, glDisablei, (GLenum cap, GLuint index))                                                                                       \
   X(void, glBlendFunci, (GLuint buffer, GLenum source, GLenum destination))                                                             \
   X(void, glBlendColor, (GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha))                                                      \
   X(void, glColorMaski, (GLuint buffer, GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha))                               \
   X(void, glViewport, (GLint x, GLint y, GLsizei width, GLsizei height))                                                                \
   X(void, glPixelStorei, (GLenum name, GLint value))                                                                                    \
   X(GLuint, glCreateShader, (GLenum type))                                                                                              \
   X(void, glShaderSource, (GLuint shader, GLsizei count, const GLchar* const* strings, const GLint* lengths))                           \
   X(void, glCompileShader, (GLuint shader))                                                                                             \
   X(void, glGetShaderiv, (GLuint shader, GLenum name, GLint * value))                                                                   \
   X(void, glGetShaderInfoLog, (GLuint shader, GLsizei buffer_size, GLsizei * length, GLchar * log))                                     \
   X(void, glDeleteShader, (GLuint shader))                                                                                              \
   X(GLuint, glCreateProgram, ())                                                                                                        \
   X(void, glAttachShader, (GLuint program, GLuint shader))                                                                              \
   X(void, glDetachShader, (GLuint program, GLuint shader))                                                                              \
   X(void, glLinkProgram, (GLuint program))                                                                                              \
   X(void, glGetProgramiv, (GLuint program, GLenum name, GLint * value))                                                                 \
   X(void, glGetProgramInfoLog, (GLuint program, GLsizei buffer_size, GLsizei * length, GLchar * log))                                   \
   X(void, glDeleteProgram, (GLuint program))                                                                                            \
   X(void, glUseProgram, (GLuint program))                                                                                               \
   X(GLint, glGetUniformLocation, (GLuint program, const GLchar* name))                                                                  \
   X(GLuint, glGetUniformBlockIndex, (GLuint program, const GLchar* name))                                                               \
   X(void, glUniformBlockBinding, (GLuint program, GLuint block, GLuint binding))                                                        \
   X(void, glProgramUniform1i, (GLuint program, GLint location, GLint value))                                                            \
   X(void, glProgramUniform1f, (GLuint program, GLint location, GLfloat value))                                                          \
   X(void, glProgramUniform2f, (GLuint program, GLint location, GLfloat x, GLfloat y))                                                   \
   X(void, glProgramUniform3f, (GLuint program, GLint location, GLfloat x, GLfloat y, GLfloat z))                                        \
   X(void, glProgramUniform4f, (GLuint program, GLint location, GLfloat x, GLfloat y, GLfloat z, GLfloat w))                             \
   X(void, glProgramUniform3i, (GLuint program, GLint location, GLint x, GLint y, GLint z))                                              \
   X(void, glProgramUniformMatrix3fv, (GLuint program, GLint location, GLsizei count, GLboolean transpose, const GLfloat* m))            \
   X(void, glProgramUniformMatrix4fv, (GLuint program, GLint location, GLsizei count, GLboolean transpose, const GLfloat* m))            \
   X(void, glCreateVertexArrays, (GLsizei count, GLuint * arrays))                                                                       \
   X(void, glDeleteVertexArrays, (GLsizei count, const GLuint* arrays))                                                                  \
   X(void, glBindVertexArray, (GLuint array))                                                                                            \
   X(void, glDepthFunc, (GLenum function))                                                                                               \
   X(void, glEnable, (GLenum capability))                                                                                                \
   X(void, glClearBufferfv, (GLenum buffer, GLint drawbuffer, const GLfloat* value))                                                     \
   X(void, glClearNamedFramebufferiv, (GLuint framebuffer, GLenum buffer, GLint drawbuffer, const GLint* value))                         \
   X(void, glStencilFunc, (GLenum function, GLint reference, GLuint mask))                                                               \
   X(void, glStencilOp, (GLenum stencil_fail, GLenum depth_fail, GLenum pass))                                                           \
   X(void, glStencilMask, (GLuint mask))                                                                                                 \
   X(void, glCreateQueries, (GLenum target, GLsizei count, GLuint * queries))                                                            \
   X(void, glDeleteQueries, (GLsizei count, const GLuint* queries))                                                                      \
   X(void, glBeginQuery, (GLenum target, GLuint query))                                                                                  \
   X(void, glEndQuery, (GLenum target))                                                                                                  \
   X(void, glGetQueryObjectiv, (GLuint query, GLenum name, GLint * value))                                                               \
   X(void, glGetQueryObjectui64v, (GLuint query, GLenum name, GLuint64 * value))                                                         \
   X(void, glColorMask, (GLboolean r, GLboolean g, GLboolean b, GLboolean a))                                                            \
   X(void, glDrawArrays, (GLenum mode, GLint first, GLsizei count))                                                                      \
   X(void, glCreateBuffers, (GLsizei count, GLuint * buffers))                                                                           \
   X(void, glDeleteBuffers, (GLsizei count, const GLuint* buffers))                                                                      \
   X(void, glNamedBufferData, (GLuint buffer, GLsizeiptr size, const void* data, GLenum usage))                                          \
   X(void, glNamedBufferSubData, (GLuint buffer, GLintptr offset, GLsizeiptr size, const void* data))                                    \
   X(void, glGetNamedBufferSubData, (GLuint buffer, GLintptr offset, GLsizeiptr size, void* data))                                       \
   X(void, glCopyNamedBufferSubData, (GLuint source, GLuint target, GLintptr source_offset, GLintptr target_offset, GLsizeiptr size))    \
   X(void,                                                                                                                               \
     glClearNamedBufferSubData,                                                                                                          \
     (GLuint buffer, GLenum format, GLintptr offset, GLsizeiptr size, GLenum data_format, GLenum type, const void* data))                \
   X(void, glNamedBufferStorage, (GLuint buffer, GLsizeiptr size, const void* data, GLbitfield flags))                                   \
   X(void*, glMapNamedBufferRange, (GLuint buffer, GLintptr offset, GLsizeiptr length, GLbitfield access))                               \
   X(void, glBindBufferBase, (GLenum target, GLuint index, GLuint buffer))                                                               \
   X(void, glBindBufferRange, (GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size))                            \
   X(void, glTransformFeedbackVaryings, (GLuint program, GLsizei count, const GLchar* const* names, GLenum mode))                        \
   X(void, glBeginTransformFeedback, (GLenum mode))                                                                                      \
   X(void, glEndTransformFeedback, ())                                                                                                   \
   X(void, glCreateTextures, (GLenum target, GLsizei count, GLuint * textures))                                                          \
   X(void, glTextureSubImage2D, (GLuint, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*))                            \
   X(void, glDeleteTextures, (GLsizei count, const GLuint* textures))                                                                    \
   X(void, glTextureStorage2D, (GLuint texture, GLsizei levels, GLenum format, GLsizei width, GLsizei height))                           \
   X(void, glTextureParameteri, (GLuint texture, GLenum name, GLint value))                                                              \
   X(void, glTextureStorage3D, (GLuint texture, GLsizei levels, GLenum format, GLsizei width, GLsizei height, GLsizei depth))            \
   X(void, glTextureSubImage3D, (GLuint, GLint, GLint, GLint, GLint, GLsizei, GLsizei, GLsizei, GLenum, GLenum, const void*))            \
   X(void, glBindImageTexture, (GLuint unit, GLuint texture, GLint level, GLboolean layered, GLint layer, GLenum access, GLenum format)) \
   X(void, glBindTextureUnit, (GLuint unit, GLuint texture))                                                                             \
   X(void, glGetTextureImage, (GLuint texture, GLint level, GLenum format, GLenum type, GLsizei buffer_size, void* pixels))              \
   X(void,                                                                                                                               \
     glGetTextureSubImage,                                                                                                               \
     (GLuint texture,                                                                                                                    \
      GLint level,                                                                                                                       \
      GLint x,                                                                                                                           \
      GLint y,                                                                                                                           \
      GLint z,                                                                                                                           \
      GLsizei width,                                                                                                                     \
      GLsizei height,                                                                                                                    \
      GLsizei depth,                                                                                                                     \
      GLenum format,                                                                                                                     \
      GLenum type,                                                                                                                       \
      GLsizei buffer_size,                                                                                                               \
      void* pixels))                                                                                                                     \
   X(void,                                                                                                                               \
     glCopyImageSubData,                                                                                                                 \
     (GLuint source,                                                                                                                     \
      GLenum source_target,                                                                                                              \
      GLint source_level,                                                                                                                \
      GLint source_x,                                                                                                                    \
      GLint source_y,                                                                                                                    \
      GLint source_z,                                                                                                                    \
      GLuint destination,                                                                                                                \
      GLenum destination_target,                                                                                                         \
      GLint destination_level,                                                                                                           \
      GLint destination_x,                                                                                                               \
      GLint destination_y,                                                                                                               \
      GLint destination_z,                                                                                                               \
      GLsizei width,                                                                                                                     \
      GLsizei height,                                                                                                                    \
      GLsizei depth))                                                                                                                    \
   X(void, glCreateFramebuffers, (GLsizei count, GLuint * framebuffers))                                                                 \
   X(void, glDeleteFramebuffers, (GLsizei count, const GLuint* framebuffers))                                                            \
   X(void, glBindFramebuffer, (GLenum target, GLuint framebuffer))                                                                       \
   X(void, glNamedFramebufferTexture, (GLuint framebuffer, GLenum attachment, GLuint texture, GLint level))                              \
   X(void, glNamedFramebufferDrawBuffers, (GLuint framebuffer, GLsizei count, const GLenum* buffers))                                    \
   X(void, glDispatchCompute, (GLuint groups_x, GLuint groups_y, GLuint groups_z))                                                       \
   X(void, glMemoryBarrier, (GLbitfield barriers))                                                                                       \
   X(GLsync, glFenceSync, (GLenum condition, GLbitfield flags))                                                                          \
   X(GLenum, glClientWaitSync, (GLsync sync, GLbitfield flags, GLuint64 timeout))                                                        \
   X(void, glDeleteSync, (GLsync sync))

// The loaded functions live in a namespace, so they never clash with the functions of a GL library linked into the
// same program (Emscripten links its WebGL functions under the standard names).
namespace glfunctions
{
#define GL_DECLARE_FUNCTION(return_type, name, parameters)     \
   using PFN_##name = return_type(GL_LOADER_CALL*) parameters; \
   extern PFN_##name name;
GL_FUNCTION_LIST(GL_DECLARE_FUNCTION)
#undef GL_DECLARE_FUNCTION
}  // namespace glfunctions
using namespace glfunctions;

/// \brief loads every function above through GLFW; needs a current OpenGL 4.5 context. Also lets the driver build
/// shaders on its own threads when it offers GL_KHR_parallel_shader_compile.
/// \return false when the driver lacks some; missing then lists their names
bool loadGlFunctions(std::string& missing);

/// \brief returns true when the driver builds shaders in the background, so GL_COMPLETION_STATUS_KHR can be polled
/// instead of waiting for a compile or link to finish. Valid after loadGlFunctions.
bool hasParallelShaderCompile();

/// \brief the functions that save a linked program and restore it later (see programbinarycache)
struct ProgramBinaryFunctions
{
   void(GL_LOADER_CALL* get_integer)(GLenum name, GLint* data) = nullptr;
   void(GL_LOADER_CALL* parameter)(GLuint program, GLenum name, GLint value) = nullptr;
   void(GL_LOADER_CALL* get_binary)(GLuint program, GLsizei size, GLsizei* length, GLenum* format, void* binary) = nullptr;
   void(GL_LOADER_CALL* load_binary)(GLuint program, GLenum format, const void* binary, GLsizei length) = nullptr;
};

/// \brief returns the program binary functions, or nullptr when the driver has none or offers no binary format, as
/// in a browser. Valid after loadGlFunctions.
const ProgramBinaryFunctions* programBinaryFunctions();

#endif  // GL_H
