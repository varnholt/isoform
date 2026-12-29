#include "gpu/pathdenoiser.h"

#include <initializer_list>
#include <iterator>

#include "core/embeddedfiles.h"
#include "gpu/gl.h"
#include "gpu/glversion.h"

namespace
{
constexpr GLsizei fullscreen_triangle_vertices = 3;

bool buildFullscreen(ShaderProgram& program, const char* file, std::string& error)
{
   const auto vertex = embeddedText("shaders/fullscreen.glsl");
   const auto fragment = embeddedText(file);
   return program.buildGraphics({glversion::glslHeader(), vertex}, {glversion::glslHeader(), fragment}, error);
}

void bindTextures(std::initializer_list<GLuint> textures)
{
   GLuint unit = 0;
   for (const GLuint texture : textures)
   {
      glBindTextureUnit(unit++, texture);
   }
}
}  // namespace

PathDenoiser::~PathDenoiser()
{
   for (const GLuint framebuffer :
        {_pass_framebuffer, _halves[0].framebuffer, _halves[1].framebuffer, _feature_framebuffer, _compared_framebuffer, _result_framebuffer
        })
   {
      if (framebuffer != 0)
      {
         glDeleteFramebuffers(1, &framebuffer);
      }
   }
   for (const GLuint texture :
        {_pass_light,
         _halves[0].sum,
         _halves[0].squares,
         _halves[1].sum,
         _halves[1].squares,
         _features[0],
         _features[1],
         _features[2],
         _compared[0],
         _compared[1],
         _result})
   {
      if (texture != 0)
      {
         glDeleteTextures(1, &texture);
      }
   }
}

bool PathDenoiser::initialize(const glm::ivec2& size, std::string& error)
{
   _size = size;
   if (!buildFullscreen(_accumulate, "shaders/pathaccumulate.glsl", error) ||
       !buildFullscreen(_prepare, "shaders/pathfilterinput.glsl", error) || !buildFullscreen(_filter, "shaders/pathfilter.glsl", error))
   {
      return false;
   }
   _pass_light = createTexture();
   _pass_framebuffer = createFramebuffer(&_pass_light, 1);
   for (Half& half : _halves)
   {
      half.sum = createTexture();
      half.squares = createTexture();
      const std::array<GLuint, 2> textures{half.sum, half.squares};
      half.framebuffer = createFramebuffer(textures.data(), static_cast<int>(textures.size()));
   }
   for (GLuint& feature : _features)
   {
      feature = createTexture();
   }
   _feature_framebuffer = createFramebuffer(_features.data(), static_cast<int>(_features.size()));
   for (GLuint& compared : _compared)
   {
      compared = createTexture();
   }
   _compared_framebuffer = createFramebuffer(_compared.data(), static_cast<int>(_compared.size()));
   _result = createTexture();
   _result_framebuffer = createFramebuffer(&_result, 1);
   return true;
}

GLuint PathDenoiser::createTexture()
{
   GLuint texture = 0;
   glCreateTextures(GL_TEXTURE_2D, 1, &texture);
   glTextureStorage2D(texture, 1, GL_RGBA32F, _size.x, _size.y);
   glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
   glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
   return texture;
}

GLuint PathDenoiser::createFramebuffer(const GLuint* textures, int count)
{
   constexpr std::array<GLenum, feature_count> attachments{GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT0 + 1, GL_COLOR_ATTACHMENT0 + 2};
   GLuint framebuffer = 0;
   glCreateFramebuffers(1, &framebuffer);
   for (int i = 0; i < count; ++i)
   {
      glNamedFramebufferTexture(framebuffer, attachments.at(static_cast<std::size_t>(i)), textures[i], 0);
   }
   glNamedFramebufferDrawBuffers(framebuffer, count, attachments.data());
   return framebuffer;
}

GLuint PathDenoiser::passFramebuffer() const
{
   return _pass_framebuffer;
}

GLuint PathDenoiser::featureFramebuffer() const
{
   return _feature_framebuffer;
}

void PathDenoiser::addPass(int pass)
{
   glBindFramebuffer(GL_FRAMEBUFFER, _halves.at(static_cast<std::size_t>(pass) % half_count).framebuffer);
   glViewport(0, 0, _size.x, _size.y);
   glUseProgram(_accumulate.id());
   for (GLuint buffer = 0; buffer < 2; ++buffer)
   {
      glBlendFunci(buffer, GL_ONE, GL_ONE);
   }
   if (pass >= static_cast<int>(half_count))
   {
      glEnable(GL_BLEND);  // the first pass of a half replaces what the new textures held
   }
   bindTextures({_pass_light});
   glDrawArrays(GL_TRIANGLES, 0, fullscreen_triangle_vertices);
   glDisable(GL_BLEND);
}

GLuint PathDenoiser::filter(float exposure, const std::function<void()>& draw)
{
   glDisable(GL_BLEND);
   glViewport(0, 0, _size.x, _size.y);
   glBindFramebuffer(GL_FRAMEBUFFER, _compared_framebuffer);
   glUseProgram(_prepare.id());
   glProgramUniform1f(_prepare.id(), _prepare.uniformLocation("u_exposure"), exposure);
   bindTextures({_halves[0].sum, _halves[0].squares, _halves[1].sum, _halves[1].squares, _features[1], _features[2]});
   draw();

   glBindFramebuffer(GL_FRAMEBUFFER, _result_framebuffer);
   glUseProgram(_filter.id());
   bindTextures({_halves[0].sum, _halves[1].sum, _compared[0], _compared[1], _features[0], _features[1], _features[2]});
   draw();
   return _result;
}
