#include "gpu/programbuild.h"
#include "gpu/glversion.h"

#include <utility>

#include "gpu/frametimings.h"
#include "gpu/gl.h"
#include "gpu/shaderprogram.h"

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

const char* stageName(GLenum type)
{
   switch (type)
   {
      case GL_VERTEX_SHADER:
         return "vertex shader";
      case GL_FRAGMENT_SHADER:
         return "fragment shader";
      default:
         return "compute shader";
   }
}
}  // namespace

ProgramBuild::ProgramBuild(std::stop_token stop) : _stop(std::move(stop))
{
}

ProgramBuild::~ProgramBuild()
{
   release();
}

ProgramBuild::ProgramBuild(ProgramBuild&& other) noexcept
    : _stages(std::exchange(other._stages, {})), _program(std::exchange(other._program, 0)), _stop(std::move(other._stop))
{
}

ProgramBuild& ProgramBuild::operator=(ProgramBuild&& other) noexcept
{
   if (this != &other)
   {
      release();
      _stages = std::exchange(other._stages, {});
      _program = std::exchange(other._program, 0);
      _stop = std::move(other._stop);
   }
   return *this;
}

void ProgramBuild::startGraphics(const std::vector<std::string_view>& vertex, const std::vector<std::string_view>& fragment)
{
   release();
   addStage(GL_VERTEX_SHADER, vertex);
   addStage(GL_FRAGMENT_SHADER, fragment);
   link();
}

void ProgramBuild::startCompute(const std::vector<std::string_view>& compute)
{
   release();
   // OpenGL 4.1 has no compute shaders: leave the build empty so finish() reports it and the caller falls back
   if (glversion::isPortable())
   {
      return;
   }
   addStage(GL_COMPUTE_SHADER, compute);
   link();
}

bool ProgramBuild::isStarted() const
{
   return _program != 0;
}

bool ProgramBuild::isReady() const
{
   if ((_program == 0) || !hasParallelShaderCompile())
   {
      return true;
   }
   GLint complete = GL_FALSE;
   glGetProgramiv(_program, GL_COMPLETION_STATUS_KHR, &complete);
   return complete != GL_FALSE;
}

bool ProgramBuild::finish(ShaderProgram& program, std::string& log)
{
   program = ShaderProgram();
   log.clear();
   if (_program == 0)
   {
      log = glversion::isPortable() ? "compute shaders need OpenGL 4.3 or newer" : "nothing was built";
      return false;
   }

   GLint linked = GL_FALSE;
   {
      FrameTimer timer(FrameStage::LinkStatus);
      glGetProgramiv(_program, GL_LINK_STATUS, &linked);
   }
   if (linked == GL_FALSE)
   {
      // a stage that does not compile explains more than the linker, which only says it got a broken stage
      for (const auto& stage : _stages)
      {
         GLint compiled = GL_FALSE;
         glGetShaderiv(stage.shader, GL_COMPILE_STATUS, &compiled);
         if (compiled == GL_FALSE)
         {
            log = std::string(stageName(stage.type)) + ":\n" + infoLog(stage.shader, glGetShaderiv, glGetShaderInfoLog);
            break;
         }
      }
      if (log.empty())
      {
         log = infoLog(_program, glGetProgramiv, glGetProgramInfoLog);
      }
      release();
      return false;
   }

   for (const auto& stage : _stages)
   {
      glDetachShader(_program, stage.shader);
      glDeleteShader(stage.shader);
   }
   _stages.clear();
   program = ShaderProgram(std::exchange(_program, 0));
   return true;
}

void ProgramBuild::addStage(unsigned int type, const std::vector<std::string_view>& parts)
{
   if (_stop.stop_requested())
   {
      return;
   }
   std::vector<const GLchar*> strings;
   std::vector<GLint> lengths;
   for (const auto& part : parts)
   {
      strings.push_back(part.data());
      lengths.push_back(static_cast<GLint>(part.size()));
   }

   const auto shader = glCreateShader(type);
   glShaderSource(shader, static_cast<GLsizei>(strings.size()), strings.data(), lengths.data());
   glCompileShader(shader);
   _stages.push_back({type, shader});
}

void ProgramBuild::link()
{
   // A driver compile cannot be interrupted. Skip the expensive link if the request changed during it.
   if (_stop.stop_requested())
   {
      return;
   }
   // linking right away does not wait for the compiles: the driver queues the link behind them, and a stage that
   // fails makes the link fail, which finish() then explains
   _program = glCreateProgram();
   for (const auto& stage : _stages)
   {
      glAttachShader(_program, stage.shader);
   }
   glLinkProgram(_program);
}

void ProgramBuild::release()
{
   for (const auto& stage : _stages)
   {
      glDeleteShader(stage.shader);
   }
   _stages.clear();
   if (_program != 0)
   {
      glDeleteProgram(_program);
      _program = 0;
   }
}
