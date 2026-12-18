#include "gpu/shaderprogram.h"

#include <utility>

#include "gpu/gl.h"

namespace
{
// reads the info log of a shader or a program, using the matching pair of query functions
std::string infoLog(GLuint object, PFN_glGetShaderiv get_value, PFN_glGetShaderInfoLog get_log)
{
   GLint length = 0;
   get_value(object, GL_INFO_LOG_LENGTH, &length);
   if (length <= 0)
   {
      return {};
   }
   std::string log(static_cast<std::size_t>(length), '\0');
   GLsizei written = 0;
   get_log(object, length, &written, log.data());
   log.resize(static_cast<std::size_t>(written));
   return log;
}

// returns the compiled shader, or 0 with the compiler log
GLuint compileStage(GLenum stage, const std::vector<std::string_view>& parts, std::string& log)
{
   std::vector<const GLchar*> strings;
   std::vector<GLint> lengths;
   for (const auto& part : parts)
   {
      strings.push_back(part.data());
      lengths.push_back(static_cast<GLint>(part.size()));
   }

   const auto shader = glCreateShader(stage);
   glShaderSource(shader, static_cast<GLsizei>(strings.size()), strings.data(), lengths.data());
   glCompileShader(shader);

   GLint compiled = GL_FALSE;
   glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
   if (compiled == GL_FALSE)
   {
      log = infoLog(shader, glGetShaderiv, glGetShaderInfoLog);
      glDeleteShader(shader);
      return 0;
   }
   return shader;
}

// links the compiled stages into a program and deletes them; returns the program, or 0 with the linker log
GLuint linkStages(const std::vector<GLuint>& stages, std::string& log)
{
   const auto program = glCreateProgram();
   for (const auto stage : stages)
   {
      glAttachShader(program, stage);
   }
   glLinkProgram(program);
   for (const auto stage : stages)
   {
      glDetachShader(program, stage);
      glDeleteShader(stage);
   }

   GLint linked = GL_FALSE;
   glGetProgramiv(program, GL_LINK_STATUS, &linked);
   if (linked == GL_FALSE)
   {
      log = infoLog(program, glGetProgramiv, glGetProgramInfoLog);
      glDeleteProgram(program);
      return 0;
   }
   return program;
}
}  // namespace

ShaderProgram::~ShaderProgram()
{
   release();
}

ShaderProgram::ShaderProgram(ShaderProgram&& other) noexcept : _program(std::exchange(other._program, 0))
{
}

ShaderProgram& ShaderProgram::operator=(ShaderProgram&& other) noexcept
{
   if (this != &other)
   {
      release();
      _program = std::exchange(other._program, 0);
   }
   return *this;
}

bool ShaderProgram::buildGraphics(
   const std::vector<std::string_view>& vertex,
   const std::vector<std::string_view>& fragment,
   std::string& log
)
{
   release();
   log.clear();

   const auto vertex_shader = compileStage(GL_VERTEX_SHADER, vertex, log);
   if (vertex_shader == 0)
   {
      log = "vertex shader:\n" + log;
      return false;
   }

   const auto fragment_shader = compileStage(GL_FRAGMENT_SHADER, fragment, log);
   if (fragment_shader == 0)
   {
      glDeleteShader(vertex_shader);
      log = "fragment shader:\n" + log;
      return false;
   }

   _program = linkStages({vertex_shader, fragment_shader}, log);
   return _program != 0;
}

bool ShaderProgram::buildCompute(const std::vector<std::string_view>& compute, std::string& log)
{
   release();
   log.clear();

   const auto compute_shader = compileStage(GL_COMPUTE_SHADER, compute, log);
   if (compute_shader == 0)
   {
      log = "compute shader:\n" + log;
      return false;
   }

   _program = linkStages({compute_shader}, log);
   return _program != 0;
}

bool ShaderProgram::isValid() const
{
   return _program != 0;
}

unsigned int ShaderProgram::id() const
{
   return _program;
}

int ShaderProgram::uniformLocation(const char* name) const
{
   return glGetUniformLocation(_program, name);
}

void ShaderProgram::release()
{
   if (_program != 0)
   {
      glDeleteProgram(_program);
      _program = 0;
   }
}
