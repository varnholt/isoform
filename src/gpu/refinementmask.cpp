#include "gpu/refinementmask.h"
#include "gpu/glversion.h"

#include "core/embeddedfiles.h"
#include "gpu/gl.h"
#include "gpu/shaderprogram.h"

namespace
{
constexpr GLint marked = 1;
constexpr GLuint scene_color_unit = 0;
constexpr GLuint scene_pick_unit = 1;
constexpr GLuint first_color_unit = 2;
constexpr GLenum scene_color_format = GL_RGBA16F;  // as the renderer's scene images, so they can be copied
constexpr GLenum scene_pick_format = GL_RGBA32F;
constexpr GLsizei fullscreen_triangle_vertices = 3;
}  // namespace

bool RefinementMask::buildProgram(ShaderProgram& program, std::string& error)
{
   return program.buildGraphics(
      {glversion::glslHeader(), embeddedText("shaders/fullscreen.glsl")},
      {glversion::glslHeader(), embeddedText("shaders/refinementmask.glsl")},
      error
   );
}

void RefinementMask::resize(unsigned int scene_framebuffer, const glm::ivec2& size)
{
   if ((size == _size) && (_stencil != 0))
   {
      return;
   }
   release();
   glCreateTextures(GL_TEXTURE_2D, 1, &_stencil);
   glTextureStorage2D(_stencil, 1, GL_DEPTH24_STENCIL8, size.x, size.y);
   glCreateTextures(GL_TEXTURE_2D, 1, &_first_color);
   glTextureStorage2D(_first_color, 1, scene_color_format, size.x, size.y);
   glCreateTextures(GL_TEXTURE_2D, 1, &_first_pick);
   glTextureStorage2D(_first_pick, 1, scene_pick_format, size.x, size.y);
   if (_framebuffer == 0)
   {
      glCreateFramebuffers(1, &_framebuffer);
      const GLenum none = GL_NONE;
      glNamedFramebufferDrawBuffers(_framebuffer, 1, &none);
   }
   glNamedFramebufferTexture(_framebuffer, GL_DEPTH_STENCIL_ATTACHMENT, _stencil, 0);
   glNamedFramebufferTexture(scene_framebuffer, GL_DEPTH_STENCIL_ATTACHMENT, _stencil, 0);
   _size = size;
}

void RefinementMask::mark(const ShaderProgram& program, unsigned int scene_color, unsigned int scene_pick)
{
   glCopyImageSubData(scene_color, GL_TEXTURE_2D, 0, 0, 0, 0, _first_color, GL_TEXTURE_2D, 0, 0, 0, 0, _size.x, _size.y, 1);
   glCopyImageSubData(scene_pick, GL_TEXTURE_2D, 0, 0, 0, 0, _first_pick, GL_TEXTURE_2D, 0, 0, 0, 0, _size.x, _size.y, 1);
   const GLint unmarked = 0;
   glStencilMask(0xFF);
   glClearNamedFramebufferiv(_framebuffer, GL_STENCIL, 0, &unmarked);
   glStencilFunc(GL_ALWAYS, marked, 0xFF);
   glBindTextureUnit(scene_pick_unit, scene_pick);
   glBindTextureUnit(scene_color_unit, scene_color);
   drawPass(program, 0, GL_REPLACE);
   glBindTextureUnit(scene_pick_unit, 0);
}

void RefinementMask::narrow(const ShaderProgram& program, unsigned int scene_color, int samples)
{
   if ((samples != settling_samples) && (samples != glass_samples))
   {
      return;
   }
   glStencilFunc(GL_EQUAL, marked, 0xFF);
   glBindTextureUnit(scene_color_unit, scene_color);
   glBindTextureUnit(scene_pick_unit, _first_pick);
   glBindTextureUnit(first_color_unit, _first_color);
   drawPass(program, (samples == settling_samples) ? 1 : 2, GL_ZERO);
   glBindTextureUnit(scene_pick_unit, 0);
   glBindTextureUnit(first_color_unit, 0);
}

void RefinementMask::drawPass(const ShaderProgram& program, int stage, unsigned int stencil_operation)
{
   glBindFramebuffer(GL_FRAMEBUFFER, _framebuffer);
   glViewport(0, 0, _size.x, _size.y);
   glEnable(GL_STENCIL_TEST);
   glStencilOp(GL_KEEP, GL_KEEP, stencil_operation);
   glProgramUniform1i(program.id(), program.uniformLocation("u_stage"), stage);
   glUseProgram(program.id());
   glDrawArrays(GL_TRIANGLES, 0, fullscreen_triangle_vertices);
   glBindTextureUnit(scene_color_unit, 0);
   glDisable(GL_STENCIL_TEST);
   glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
}

unsigned int RefinementMask::firstColor() const
{
   return _first_color;
}

unsigned int RefinementMask::firstPick() const
{
   return _first_pick;
}

void RefinementMask::begin()
{
   glEnable(GL_STENCIL_TEST);
   glStencilFunc(GL_EQUAL, marked, 0xFF);
   glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
}

void RefinementMask::end()
{
   glDisable(GL_STENCIL_TEST);
}

void RefinementMask::release()
{
   for (auto* texture : {&_stencil, &_first_color, &_first_pick})
   {
      if (*texture != 0)
      {
         glDeleteTextures(1, texture);
         *texture = 0;
      }
   }
   if (_framebuffer != 0)
   {
      glDeleteFramebuffers(1, &_framebuffer);
      _framebuffer = 0;
   }
   _size = glm::ivec2(0);
}
