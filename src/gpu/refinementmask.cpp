#include "gpu/refinementmask.h"
#include "gpu/glversion.h"

#include "core/embeddedfiles.h"
#include "gpu/gl.h"

#include <utility>

namespace
{
constexpr GLint marked = 1;
constexpr GLuint scene_color_unit = 0;
constexpr GLuint scene_pick_unit = 1;
constexpr GLuint first_color_unit = 2;
constexpr GLuint listed_color_unit = 0;  // as the resolve shader reads them
constexpr GLuint index_unit = 1;
constexpr GLuint index_image_unit = 0;
constexpr GLuint stencil_unit = 0;                            // as the list shader reads it
constexpr int list_tile = 8;                                  // the list shader's work group: one tile of pixels
constexpr GLsizeiptr list_header_bytes = 4 * sizeof(GLuint);  // the count, padded as the shaders declare it
constexpr GLenum scene_color_format = GL_RGBA16F;             // as the renderer's scene images, so they can be copied
constexpr GLenum scene_pick_format = GL_RGBA32F;
constexpr GLsizei fullscreen_triangle_vertices = 3;
}  // namespace

bool RefinementMask::buildPrograms(Programs& programs, std::string& error)
{
   const auto build = [&](ShaderProgram& program, const char* fragment)
   {
      return program.buildGraphics(
         {glversion::glslHeader(), embeddedText("shaders/fullscreen.glsl")}, {glversion::glslHeader(), embeddedText(fragment)}, error
      );
   };
   if (!build(programs.mark, "shaders/refinementmask.glsl") || !build(programs.resolve, "shaders/refinementresolve.glsl"))
   {
      return false;
   }
   // listing needs a compute shader: on OpenGL 4.1 the marked pixels are always shaded in place
   return glversion::isPortable() ||
          programs.list.buildCompute({glversion::glslHeader(), embeddedText("shaders/refinementlist.glsl")}, error);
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
   // the list is made from the stencil, read as a texture (OpenGL 4.3; 4.1 makes no list)
   if (!glversion::isPortable())
   {
      glTextureParameteri(_stencil, GL_DEPTH_STENCIL_TEXTURE_MODE, static_cast<GLint>(GL_STENCIL_INDEX));
   }
   glTextureParameteri(_stencil, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_NEAREST));
   glTextureParameteri(_stencil, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_NEAREST));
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

   const auto pixels = static_cast<GLsizeiptr>(size.x) * size.y;
   glCreateBuffers(1, &_list);
   glNamedBufferData(_list, list_header_bytes + pixels * static_cast<GLsizeiptr>(sizeof(GLuint)), nullptr, GL_DYNAMIC_COPY);
   for (auto [texture, format] : {std::pair{&_index, GL_R32UI}, std::pair{&_listed_color, scene_color_format}})
   {
      glCreateTextures(GL_TEXTURE_2D, 1, texture);
      glTextureStorage2D(*texture, 1, format, size.x, size.y);
      glTextureParameteri(*texture, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_NEAREST));
      glTextureParameteri(*texture, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_NEAREST));
   }
   if (_listed_framebuffer == 0)
   {
      glCreateFramebuffers(1, &_listed_framebuffer);
   }
   glNamedFramebufferTexture(_listed_framebuffer, GL_COLOR_ATTACHMENT0, _listed_color, 0);
   _size = size;
}

void RefinementMask::mark(const Programs& programs, unsigned int scene_color, unsigned int scene_pick)
{
   glCopyImageSubData(scene_color, GL_TEXTURE_2D, 0, 0, 0, 0, _first_color, GL_TEXTURE_2D, 0, 0, 0, 0, _size.x, _size.y, 1);
   glCopyImageSubData(scene_pick, GL_TEXTURE_2D, 0, 0, 0, 0, _first_pick, GL_TEXTURE_2D, 0, 0, 0, 0, _size.x, _size.y, 1);
   const GLint unmarked = 0;
   glStencilMask(0xFF);
   glClearNamedFramebufferiv(_framebuffer, GL_STENCIL, 0, &unmarked);
   glStencilFunc(GL_ALWAYS, marked, 0xFF);
   glBindTextureUnit(scene_pick_unit, scene_pick);
   glBindTextureUnit(scene_color_unit, scene_color);
   drawPass(programs.mark, 0, GL_REPLACE);
   glBindTextureUnit(scene_pick_unit, 0);
   _listed = false;
}

void RefinementMask::narrow(const Programs& programs, unsigned int scene_color, int samples)
{
   if ((samples != settling_samples) && (samples != glass_samples))
   {
      return;
   }
   glStencilFunc(GL_EQUAL, marked, 0xFF);
   glBindTextureUnit(scene_color_unit, scene_color);
   glBindTextureUnit(scene_pick_unit, _first_pick);
   glBindTextureUnit(first_color_unit, _first_color);
   drawPass(programs.mark, (samples == settling_samples) ? 1 : 2, GL_ZERO);
   glBindTextureUnit(scene_pick_unit, 0);
   glBindTextureUnit(first_color_unit, 0);
   if (glversion::isPortable())
   {
      return;
   }
   listMarked(programs);
   _listed = true;
}

bool RefinementMask::isListed() const
{
   return _listed;
}

void RefinementMask::listMarked(const Programs& programs)
{
   static const GLuint empty = 0;
   glNamedBufferSubData(_list, 0, sizeof(empty), &empty);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, list_binding, _list);
   glBindImageTexture(index_image_unit, _index, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R32UI);
   glBindTextureUnit(stencil_unit, _stencil);
   // the stencil was just written by drawing
   glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT);
   glUseProgram(programs.list.id());
   glDispatchCompute(
      static_cast<GLuint>((_size.x + list_tile - 1) / list_tile), static_cast<GLuint>((_size.y + list_tile - 1) / list_tile), 1
   );
   glUseProgram(0);
   glBindTextureUnit(stencil_unit, 0);
   glBindImageTexture(index_image_unit, 0, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_R32UI);
   // the viewport shader reads the list, resolve() the index image
   glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT);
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

unsigned int RefinementMask::listedFramebuffer() const
{
   return _listed_framebuffer;
}

void RefinementMask::bindList() const
{
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, list_binding, _list);
}

void RefinementMask::resolve(const Programs& programs, unsigned int scene_framebuffer, int sample)
{
   glBindFramebuffer(GL_FRAMEBUFFER, scene_framebuffer);
   glViewport(0, 0, _size.x, _size.y);
   begin(sample);
   glBindTextureUnit(listed_color_unit, _listed_color);
   glBindTextureUnit(index_unit, _index);
   glUseProgram(programs.resolve.id());
   glDrawArrays(GL_TRIANGLES, 0, fullscreen_triangle_vertices);
   glBindTextureUnit(listed_color_unit, 0);
   glBindTextureUnit(index_unit, 0);
   end();
}

void RefinementMask::begin(int sample)
{
   // the running average: the new sample blends in with weight 1/(n+1); the pick target keeps the first sample
   glEnablei(GL_BLEND, 0);
   glBlendFunci(0, GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
   glBlendColor(0.0f, 0.0f, 0.0f, 1.0f / static_cast<float>(sample + 1));
   glColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
   glEnable(GL_STENCIL_TEST);
   glStencilFunc(GL_EQUAL, marked, 0xFF);
   glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
}

void RefinementMask::end()
{
   glDisable(GL_STENCIL_TEST);
   glDisablei(GL_BLEND, 0);
   glBlendColor(0.0f, 0.0f, 0.0f, 0.0f);
   glColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

void RefinementMask::release()
{
   for (auto* texture : {&_stencil, &_first_color, &_first_pick, &_index, &_listed_color})
   {
      if (*texture != 0)
      {
         glDeleteTextures(1, texture);
         *texture = 0;
      }
   }
   for (auto* framebuffer : {&_framebuffer, &_listed_framebuffer})
   {
      if (*framebuffer != 0)
      {
         glDeleteFramebuffers(1, framebuffer);
         *framebuffer = 0;
      }
   }
   if (_list != 0)
   {
      glDeleteBuffers(1, &_list);
      _list = 0;
   }
   _size = glm::ivec2(0);
   _listed = false;
}
