#include "gpu/shaderprogram.h"

#include <utility>

#include "gpu/gl.h"
#include "gpu/programbuild.h"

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

ShaderProgram::ShaderProgram(unsigned int program) : _program(program)
{
}

bool ShaderProgram::buildGraphics(
   const std::vector<std::string_view>& vertex,
   const std::vector<std::string_view>& fragment,
   std::string& log
)
{
   ProgramBuild build;
   build.startGraphics(vertex, fragment);
   return build.finish(*this, log);
}

bool ShaderProgram::buildCompute(const std::vector<std::string_view>& compute, std::string& log, const std::vector<const char*>& feedback)
{
   ProgramBuild build;
   build.startCompute(compute, feedback);
   return build.finish(*this, log);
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
