#include "gpu/programbuild.h"
#include "gpu/glversion.h"

#include <utility>

#include "gpu/frametimings.h"
#include "gpu/gl.h"
#include "gpu/glportable.h"
#include "gpu/glsl410.h"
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

// the fragment stage of a program that only captures its vertex outputs: it never runs (see glportable::capturePoints)
constexpr std::string_view unused_fragment_shader = "#version 430 core\nvoid main()\n{\n}\n";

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

ProgramBuild::ProgramBuild(StopToken stop) : _stop(std::move(stop))
{
}

ProgramBuild::~ProgramBuild()
{
   release();
}

ProgramBuild::ProgramBuild(ProgramBuild&& other) noexcept
    : _stages(std::exchange(other._stages, {})),
      _program(std::exchange(other._program, 0)),
      _stop(std::move(other._stop)),
      _sampler_units(std::exchange(other._sampler_units, {})),
      _block_bindings(std::exchange(other._block_bindings, {})),
      _compute_unsupported(std::exchange(other._compute_unsupported, false)),
      _cache_key(std::exchange(other._cache_key, {}))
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
      _sampler_units = std::exchange(other._sampler_units, {});
      _block_bindings = std::exchange(other._block_bindings, {});
      _compute_unsupported = std::exchange(other._compute_unsupported, false);
      _cache_key = std::exchange(other._cache_key, {});
   }
   return *this;
}

void ProgramBuild::startGraphics(const std::vector<std::string_view>& vertex, const std::vector<std::string_view>& fragment)
{
   release();
   _cache_key = programbinarycache::start();
   programbinarycache::addStage(_cache_key, GL_VERTEX_SHADER, vertex);
   programbinarycache::addStage(_cache_key, GL_FRAGMENT_SHADER, fragment);
   if (loadKept())
   {
      return;
   }
   addStage(GL_VERTEX_SHADER, vertex);
   addStage(GL_FRAGMENT_SHADER, fragment);
   link();
}

void ProgramBuild::startCompute(const std::vector<std::string_view>& compute, const std::vector<const char*>& feedback)
{
   release();
   if (glversion::isPortable())
   {
      if (!feedback.empty())
      {
         addStage(GL_VERTEX_SHADER, compute);
         // WebGL 2 links no program without a fragment shader, even one whose points are all discarded
         addStage(GL_FRAGMENT_SHADER, {unused_fragment_shader});
         link(feedback);
         return;
      }
      // no 4.1 form: the build counts as started and ready, and finish() reports it, so callers that wait for it do
      // not wait forever
      _compute_unsupported = true;
      return;
   }
   _cache_key = programbinarycache::start();
   programbinarycache::addStage(_cache_key, GL_COMPUTE_SHADER, compute);
   if (loadKept())
   {
      return;
   }
   addStage(GL_COMPUTE_SHADER, compute);
   link();
}

bool ProgramBuild::isStarted() const
{
   return (_program != 0) || _compute_unsupported;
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
   if (std::exchange(_compute_unsupported, false))
   {
      log = "compute shaders need OpenGL 4.3 or newer";
      return false;
   }
   if (_program == 0)
   {
      log = "nothing was built";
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
   applyBindings();
   programbinarycache::store(std::exchange(_cache_key, {}), _program);
   program = ShaderProgram(std::exchange(_program, 0));
   return true;
}

void ProgramBuild::applyBindings()
{
   for (const auto& [name, unit] : _sampler_units)
   {
      const auto location = glGetUniformLocation(_program, name.c_str());
      if (location >= 0)
      {
         glProgramUniform1i(_program, location, unit);
      }
   }
   for (const auto& [name, binding] : _block_bindings)
   {
      const auto block = glGetUniformBlockIndex(_program, name.c_str());
      if (block != GL_INVALID_INDEX)
      {
         glUniformBlockBinding(_program, block, static_cast<GLuint>(binding));
      }
   }
   _sampler_units.clear();
   _block_bindings.clear();
}

void ProgramBuild::addStage(unsigned int type, const std::vector<std::string_view>& parts)
{
   if (_stop.stopRequested())
   {
      return;
   }
   std::vector<const GLchar*> strings;
   std::vector<GLint> lengths;
   std::string portable;
   if (glversion::isPortable())
   {
      // GLSL 4.10 needs the source rewritten as a whole, and the bindings it cannot state set after linking
      std::string whole;
      for (const auto& part : parts)
      {
         whole += part;
      }
      auto glsl = glportable::toGlsl410(whole);
      portable = std::move(glsl.source);
      _sampler_units.insert(_sampler_units.end(), glsl.sampler_units.begin(), glsl.sampler_units.end());
      _block_bindings.insert(_block_bindings.end(), glsl.block_bindings.begin(), glsl.block_bindings.end());
      strings.push_back(portable.data());
      lengths.push_back(static_cast<GLint>(portable.size()));
   }
   else
   {
      for (const auto& part : parts)
      {
         strings.push_back(part.data());
         lengths.push_back(static_cast<GLint>(part.size()));
      }
   }

   const auto shader = glCreateShader(type);
   glShaderSource(shader, static_cast<GLsizei>(strings.size()), strings.data(), lengths.data());
   glCompileShader(shader);
   _stages.push_back({type, shader});
}

void ProgramBuild::link(const std::vector<const char*>& feedback)
{
   // A driver compile cannot be interrupted. Skip the expensive link if the request changed during it.
   if (_stop.stopRequested())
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
   if (!feedback.empty())
   {
      glTransformFeedbackVaryings(_program, static_cast<GLsizei>(feedback.size()), feedback.data(), GL_INTERLEAVED_ATTRIBS);
   }
   programbinarycache::prepare(_cache_key, _program);
   glLinkProgram(_program);
}

bool ProgramBuild::loadKept()
{
   if (_stop.stopRequested())
   {
      return false;
   }
   _program = programbinarycache::load(_cache_key);
   if (_program == 0)
   {
      return false;
   }
   // already kept: nothing to store when it finishes
   _cache_key = {};
   return true;
}

void ProgramBuild::release()
{
   _compute_unsupported = false;
   _cache_key = {};
   _sampler_units.clear();
   _block_bindings.clear();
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
