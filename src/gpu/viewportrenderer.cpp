#include "gpu/viewportrenderer.h"
#include "gpu/frametimings.h"
#include "gpu/gpufence.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/type_ptr.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <utility>

#include "core/embeddedfiles.h"
#include "core/scene.h"
#include "gpu/imageassets.h"
#include "gpu/gl.h"
#include "gpu/latestshaderbuild.h"
#include "gpu/shaderprogram.h"

namespace
{
constexpr auto glsl_version = "#version 450\n";

// #line restarts the line count for each part, so a line number in the compiler log is the line within that part.
// The source number names the part: 1 the generated scene code, 2 shading.glsl, 3 viewport.glsl (some drivers
// print the index of the source string instead, which is one higher)
constexpr auto scene_code_line = "#line 1 1\n";
constexpr auto shading_line = "\n#line 1 2\n";
constexpr auto viewport_main_line = "\n#line 1 3\n";

constexpr GLint scene_parameter_binding = 0;
constexpr GLuint scene_color_unit = 0;
constexpr GLuint scene_pick_unit = 1;
constexpr GLuint image_texture_unit = 2;
constexpr std::size_t maximum_image_textures = 8;
constexpr GLsizei fullscreen_triangle_vertices = 3;
constexpr int pick_channels = 4;
constexpr float no_hit = -1.0f;

// what a pick returns where nothing was hit, or before the first frame
constexpr std::array<GLfloat, pick_channels> empty_pick = {no_hit, no_hit, 0.0f, 0.0f};

struct SceneUniforms
{
   GLint inverse_view_projection = -1;
   GLint resolution = -1;
   GLint show_grid = -1;
   GLint grid_spacing = -1;
   GLint selected_id = -1;
   GLint hovered_id = -1;
   GLint draft = -1;
};

// a scene program with the locations of its uniforms
struct SceneShader
{
   ShaderProgram program;
   SceneUniforms uniforms;
   std::string code;

   void take(ShaderProgram built, const std::string& built_code)
   {
      program = std::move(built);
      uniforms.inverse_view_projection = program.uniformLocation("u_inverse_view_projection");
      uniforms.resolution = program.uniformLocation("u_resolution");
      uniforms.show_grid = program.uniformLocation("u_show_grid");
      uniforms.grid_spacing = program.uniformLocation("u_grid_spacing");
      uniforms.selected_id = program.uniformLocation("u_selected_id");
      uniforms.hovered_id = program.uniformLocation("u_hovered_id");
      uniforms.draft = program.uniformLocation("u_draft");
      code = built_code;
   }
};

// starts building the viewport program for some scene code
void startSceneBuild(ProgramBuild& build, const std::string& code)
{
   const auto shading = embeddedText("shaders/shading.glsl");
   const auto viewport_main = embeddedText("shaders/viewport.glsl");
   const auto fullscreen = embeddedText("shaders/fullscreen.glsl");
   build.startGraphics(
      {glsl_version, fullscreen}, {glsl_version, scene_code_line, code, shading_line, shading, viewport_main_line, viewport_main}
   );
}

struct CompositeUniforms
{
   GLint output_size = -1;
   GLint selected_id = -1;
};

// creates a single-level 2D texture; render targets are recreated whenever their size changes
GLuint createTexture(GLenum format, int width, int height, GLenum filter)
{
   GLuint texture = 0;
   glCreateTextures(GL_TEXTURE_2D, 1, &texture);
   glTextureStorage2D(texture, 1, format, width, height);
   glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(filter));
   glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(filter));
   glTextureParameteri(texture, GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_CLAMP_TO_EDGE));
   glTextureParameteri(texture, GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_CLAMP_TO_EDGE));
   return texture;
}

void deleteTexture(GLuint& texture)
{
   if (texture != 0)
   {
      glDeleteTextures(1, &texture);
      texture = 0;
   }
}

void deleteImageTextures(std::array<GLuint, maximum_image_textures>& textures)
{
   for (auto& texture : textures)
   {
      deleteTexture(texture);
   }
}

bool createImageTextures(
   const std::vector<std::filesystem::path>& paths,
   std::array<GLuint, maximum_image_textures>& textures,
   std::string& error
)
{
   if (paths.size() > textures.size())
   {
      error = "the scene uses more than 8 image textures";
      return false;
   }
   for (std::size_t i = 0; i < paths.size(); ++i)
   {
      ImagePixels image;
      if (!loadImagePixels(paths[i], image, error))
      {
         deleteImageTextures(textures);
         return false;
      }
      glCreateTextures(GL_TEXTURE_2D, 1, &textures[i]);
      glTextureStorage2D(textures[i], 1, GL_SRGB8_ALPHA8, image.width, image.height);
      glTextureParameteri(textures[i], GL_TEXTURE_MIN_FILTER, static_cast<GLint>(GL_LINEAR));
      glTextureParameteri(textures[i], GL_TEXTURE_MAG_FILTER, static_cast<GLint>(GL_LINEAR));
      glTextureParameteri(textures[i], GL_TEXTURE_WRAP_S, static_cast<GLint>(GL_CLAMP_TO_EDGE));
      glTextureParameteri(textures[i], GL_TEXTURE_WRAP_T, static_cast<GLint>(GL_CLAMP_TO_EDGE));
      glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
      glTextureSubImage2D(
         textures[i], 0, 0, 0, image.width, image.height, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data()
      );
      glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
   }
   return true;
}

// returns the ray through a point given in normalized device coordinates, as the viewport shader builds it
std::pair<glm::vec3, glm::vec3> rayThrough(const glm::mat4& inverse_view_projection, const glm::vec2& ndc)
{
   const auto near_point = inverse_view_projection * glm::vec4(ndc, -1.0f, 1.0f);
   const auto far_point = inverse_view_projection * glm::vec4(ndc, 1.0f, 1.0f);
   const auto origin = glm::vec3(near_point) / near_point.w;
   const auto direction = glm::normalize(glm::vec3(far_point) / far_point.w - origin);
   return {origin, direction};
}
}  // namespace

namespace
{
struct ViewTargets
{
   // the raymarched image at resolution_scale, plus the pick target
   GLuint scene_framebuffer = 0;
   GLuint scene_color = 0;
   GLuint scene_pick = 0;
   glm::ivec2 scene_size{0};

   // the image at viewport size with the selection outline; this is what the editor shows
   GLuint output_framebuffer = 0;
   GLuint output_color = 0;
   glm::ivec2 output_size{0};

   glm::mat4 last_inverse_view_projection{1.0f};
   bool has_frame = false;
   GpuFence pick_ready;

   unsigned revision_drawn = 0;
   ViewportSettings last_settings;
};
}  // namespace

struct ViewportRenderer::Impl : ViewTargets
{
   SceneShader scene_shader;  //!< the program in use; its parameters are in the parameter buffer
   SceneShader grid_shader;   //!< draws only the grid while no scene program is ready
   LatestShaderBuild background{startSceneBuild};
   std::vector<float> background_parameters;  //!< parameters for the code being built, uploaded when it is ready
   ShaderProgram composite_program;
   CompositeUniforms composite_uniforms;
   std::string failed_code;  //!< code of the last failed compile, so it is not retried every frame
   std::string compile_error;

   GLuint vertex_array = 0;
   GLuint parameter_buffer = 0;
   std::array<GLuint, maximum_image_textures> image_textures{};
   std::vector<std::filesystem::path> image_paths;
   std::array<GLuint, maximum_image_textures> pending_image_textures{};
   std::vector<std::filesystem::path> pending_image_paths;
   bool has_pending_image_textures = false;

   std::array<ViewTargets, 4> saved;
   int current = 0;
   unsigned revision = 0;
   void select(int view);

   bool compileScene(SceneShader& shader, const std::string& code, std::string& log);
   void resizeTargets(const glm::ivec2& scene, const glm::ivec2& output);
   void uploadParameters(const std::vector<float>& parameters);
   void installImageTextures(
      std::array<GLuint, maximum_image_textures>& textures,
      const std::vector<std::filesystem::path>& paths
   );
   glm::ivec2 sceneTexel(int x, int y) const;
   std::array<GLfloat, pick_channels> readPick(int x, int y) const;
   void release();
};

bool ViewportRenderer::Impl::compileScene(SceneShader& shader, const std::string& code, std::string& log)
{
   ProgramBuild build;
   startSceneBuild(build, code);
   ShaderProgram program;
   if (!build.finish(program, log))
   {
      return false;
   }
   shader.take(std::move(program), code);
   return true;
}

void ViewportRenderer::Impl::resizeTargets(const glm::ivec2& scene, const glm::ivec2& output)
{
   if (scene != scene_size)
   {
      deleteTexture(scene_color);
      deleteTexture(scene_pick);
      // linear filtering on the colour smooths the upscale while the user drags at reduced resolution
      scene_color = createTexture(GL_RGBA8, scene.x, scene.y, GL_LINEAR);
      scene_pick = createTexture(GL_RGBA32F, scene.x, scene.y, GL_NEAREST);
      glNamedFramebufferTexture(scene_framebuffer, GL_COLOR_ATTACHMENT0, scene_color, 0);
      glNamedFramebufferTexture(scene_framebuffer, GL_COLOR_ATTACHMENT1, scene_pick, 0);
      scene_size = scene;
      has_frame = false;
   }

   if (output != output_size)
   {
      deleteTexture(output_color);
      output_color = createTexture(GL_RGBA8, output.x, output.y, GL_LINEAR);
      glNamedFramebufferTexture(output_framebuffer, GL_COLOR_ATTACHMENT0, output_color, 0);
      output_size = output;
      has_frame = false;
   }
}

void ViewportRenderer::Impl::uploadParameters(const std::vector<float>& parameters)
{
   ++revision;
   // an empty buffer cannot be bound, so a scene without parameters still gets one float
   static const float unused_parameter = 0.0f;
   const auto* data = parameters.empty() ? &unused_parameter : parameters.data();
   const auto count = std::max<std::size_t>(parameters.size(), 1);
   glNamedBufferData(parameter_buffer, static_cast<GLsizeiptr>(count * sizeof(float)), data, GL_DYNAMIC_DRAW);
}

void ViewportRenderer::Impl::installImageTextures(
   std::array<GLuint, maximum_image_textures>& textures,
   const std::vector<std::filesystem::path>& paths
)
{
   deleteImageTextures(image_textures);
   image_textures = std::move(textures);
   image_paths = paths;
   textures.fill(0);
   ++revision;
}

glm::ivec2 ViewportRenderer::Impl::sceneTexel(int x, int y) const
{
   // viewport pixels have their origin top left, textures bottom left; the scene image may be smaller
   const auto flipped_y = output_size.y - 1 - y;
   return {x * scene_size.x / output_size.x, flipped_y * scene_size.y / output_size.y};
}

std::array<GLfloat, pick_channels> ViewportRenderer::Impl::readPick(int x, int y) const
{
   if (!has_frame || (x < 0) || (y < 0) || (x >= output_size.x) || (y >= output_size.y))
   {
      return empty_pick;
   }
   const auto texel = sceneTexel(x, y);
   std::array<GLfloat, pick_channels> pick = empty_pick;
   glGetTextureSubImage(scene_pick, 0, texel.x, texel.y, 0, 1, 1, 1, GL_RGBA, GL_FLOAT, static_cast<GLsizei>(sizeof(pick)), pick.data());
   return pick;
}

void ViewportRenderer::Impl::select(int view)
{
   if (view != current)
   {
      auto& targets = static_cast<ViewTargets&>(*this);
      std::swap(targets, saved.at(current));
      std::swap(targets, saved.at(view));
      current = view;
   }
   if (scene_framebuffer == 0)
   {
      glCreateFramebuffers(1, &scene_framebuffer);
      glCreateFramebuffers(1, &output_framebuffer);
      const std::array<GLenum, 2> scene_targets = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
      glNamedFramebufferDrawBuffers(scene_framebuffer, static_cast<GLsizei>(scene_targets.size()), scene_targets.data());
   }
}

void ViewportRenderer::Impl::release()
{
   deleteImageTextures(image_textures);
   deleteImageTextures(pending_image_textures);
   std::swap(static_cast<ViewTargets&>(*this), saved.at(current));
   for (auto& target : saved)
   {
      deleteTexture(target.scene_color);
      deleteTexture(target.scene_pick);
      deleteTexture(target.output_color);
      if (target.scene_framebuffer)
      {
         glDeleteFramebuffers(1, &target.scene_framebuffer);
      }
      if (target.output_framebuffer)
      {
         glDeleteFramebuffers(1, &target.output_framebuffer);
      }
   }
   if (parameter_buffer != 0)
   {
      glDeleteBuffers(1, &parameter_buffer);
   }
   if (vertex_array != 0)
   {
      glDeleteVertexArrays(1, &vertex_array);
   }
   scene_framebuffer = 0;
   output_framebuffer = 0;
   parameter_buffer = 0;
   vertex_array = 0;
}

ViewportRenderer::ViewportRenderer() : _impl(new Impl)
{
}

ViewportRenderer::~ViewportRenderer()
{
   _impl->release();
   delete _impl;
}

bool ViewportRenderer::initialize(std::string& error, bool background)
{
   if (!loadGlFunctions(error))
   {
      error = "OpenGL functions missing: " + error;
      return false;
   }

   // On drivers with native parallel compilation a blocking link query in a shared
   // context can serialize the entire share group, including the UI thread.
   if (background && !hasParallelShaderCompile())
   {
      _impl->background.enableWorker();
   }
   glCreateVertexArrays(1, &_impl->vertex_array);
   glCreateBuffers(1, &_impl->parameter_buffer);
   _impl->select(0);
   _impl->uploadParameters({});

   const auto fullscreen = embeddedText("shaders/fullscreen.glsl");
   const auto composite = embeddedText("shaders/viewportcomposite.glsl");
   if (!_impl->composite_program.buildGraphics({glsl_version, fullscreen}, {glsl_version, composite}, error))
   {
      return false;
   }
   _impl->composite_uniforms.output_size = _impl->composite_program.uniformLocation("u_output_size");
   _impl->composite_uniforms.selected_id = _impl->composite_program.uniformLocation("u_selected_id");

   // until the editor hands over a scene, and while a new one builds without the old one, an empty one shows the grid
   const auto empty_scene = generateSceneCode(Scene(), NodeLibrary(), ParameterBinding::Live);
   return _impl->compileScene(_impl->grid_shader, "#define GRID_ONLY\n" + empty_scene.code, error);
}

bool ViewportRenderer::setScene(const GeneratedScene& scene)
{
   _impl->background.cancel();
   deleteImageTextures(_impl->pending_image_textures);
   _impl->pending_image_paths.clear();
   _impl->has_pending_image_textures = false;
   const bool textures_changed = scene.image_paths != _impl->image_paths;
   std::array<GLuint, maximum_image_textures> new_textures{};
   if (textures_changed && !createImageTextures(scene.image_paths, new_textures, _impl->compile_error))
   {
      return false;
   }
   if (scene.code != _impl->scene_shader.code)
   {
      if (scene.code == _impl->failed_code)
      {
         deleteImageTextures(new_textures);
         return false;
      }
      std::string log;
      if (!_impl->compileScene(_impl->scene_shader, scene.code, log))
      {
         // the parameters belong to the new code, so the old program keeps its old parameters too
         _impl->failed_code = scene.code;
         _impl->compile_error = log;
         deleteImageTextures(new_textures);
         return false;
      }
      _impl->failed_code.clear();
      _impl->compile_error.clear();
   }
   if (textures_changed)
   {
      _impl->installImageTextures(new_textures, scene.image_paths);
   }
   _impl->compile_error.clear();
   _impl->uploadParameters(scene.parameters);
   return true;
}

bool ViewportRenderer::requestScene(const GeneratedScene& scene, bool keep_previous)
{
   deleteImageTextures(_impl->pending_image_textures);
   _impl->pending_image_paths.clear();
   _impl->has_pending_image_textures = false;
   if (!keep_previous)
   {
      ++_impl->revision;
      _impl->scene_shader = SceneShader();
   }
   if (scene.code == _impl->scene_shader.code)
   {
      // the program in use fits, so whatever was building is outdated
      _impl->background.cancel();
      if (scene.image_paths != _impl->image_paths)
      {
         std::array<GLuint, maximum_image_textures> new_textures{};
         if (!createImageTextures(scene.image_paths, new_textures, _impl->compile_error))
         {
            return false;
         }
         _impl->installImageTextures(new_textures, scene.image_paths);
      }
      _impl->compile_error.clear();
      _impl->uploadParameters(scene.parameters);
      return true;
   }
   if (scene.code == _impl->failed_code)
   {
      _impl->background.cancel();
      return false;
   }
   if (scene.image_paths != _impl->image_paths)
   {
      if (!createImageTextures(scene.image_paths, _impl->pending_image_textures, _impl->compile_error))
      {
         return false;
      }
      _impl->pending_image_paths = scene.image_paths;
      _impl->has_pending_image_textures = true;
   }
   // the program in use keeps its own parameters until the new one is ready
   _impl->background.request(scene.code);
   _impl->background_parameters = scene.parameters;
   return true;
}

std::optional<bool> ViewportRenderer::pollScene()
{
   auto result = _impl->background.poll();
   if (!result)
   {
      return std::nullopt;
   }
   if (!result->program.isValid())
   {
      deleteImageTextures(_impl->pending_image_textures);
      _impl->pending_image_paths.clear();
      _impl->has_pending_image_textures = false;
      _impl->failed_code = result->code;
      _impl->compile_error = result->log;
      return false;
   }
   _impl->scene_shader.take(std::move(result->program), result->code);
   if (_impl->has_pending_image_textures)
   {
      _impl->installImageTextures(_impl->pending_image_textures, _impl->pending_image_paths);
      _impl->pending_image_paths.clear();
      _impl->has_pending_image_textures = false;
   }
   _impl->uploadParameters(_impl->background_parameters);
   _impl->failed_code.clear();
   _impl->compile_error.clear();
   return true;
}

SceneBuildProgress ViewportRenderer::sceneBuildProgress() const
{
   SceneBuildProgress progress;
   progress.building = _impl->background.isBusy();
   if (progress.building)
   {
      progress.seconds = _impl->background.elapsedSeconds();
      progress.expected_seconds = _impl->background.expectedSeconds();
      progress.showing_previous = _impl->scene_shader.program.isValid();
   }
   return progress;
}

const std::string& ViewportRenderer::compileError() const
{
   return _impl->compile_error;
}

void ViewportRenderer::render(int width, int height, const ViewportCamera& camera, const ViewportSettings& settings, int view)
{
   _impl->select(view);
   const auto& shader = _impl->scene_shader.program.isValid() ? _impl->scene_shader : _impl->grid_shader;
   if ((width <= 0) || (height <= 0) || !shader.program.isValid())
   {
      return;
   }

   const auto scale = std::clamp(settings.resolution_scale, 0.0f, 1.0f);
   const glm::ivec2 output_size{width, height};
   const glm::ivec2 scene_size{
      std::max(1, static_cast<int>(std::lround(static_cast<float>(width) * scale))),
      std::max(1, static_cast<int>(std::lround(static_cast<float>(height) * scale)))
   };
   _impl->resizeTargets(scene_size, output_size);

   const auto inverse_view_projection = glm::inverse(camera.projection * camera.view);
   if (_impl->has_frame && _impl->revision_drawn == _impl->revision && _impl->last_settings == settings &&
       _impl->last_inverse_view_projection == inverse_view_projection)
   {
      return;
   }
   _impl->revision_drawn = _impl->revision;
   _impl->last_settings = settings;

   // the editor's UI rendering may leave these on; both passes cover every pixel without them
   glDisable(GL_DEPTH_TEST);
   glDisable(GL_BLEND);
   glDisable(GL_SCISSOR_TEST);
   glDisable(GL_CULL_FACE);
   glBindVertexArray(_impl->vertex_array);

   // pass 1: raymarch the scene into colour and pick targets

   const auto scene_program = shader.program.id();
   const auto& scene_uniforms = shader.uniforms;
   glProgramUniformMatrix4fv(scene_program, scene_uniforms.inverse_view_projection, 1, GL_FALSE, glm::value_ptr(inverse_view_projection));
   glProgramUniform2f(scene_program, scene_uniforms.resolution, static_cast<float>(scene_size.x), static_cast<float>(scene_size.y));
   glProgramUniform1i(scene_program, scene_uniforms.show_grid, settings.show_grid ? 1 : 0);
   glProgramUniform1f(scene_program, scene_uniforms.grid_spacing, settings.grid_spacing_mm);
   glProgramUniform1i(scene_program, scene_uniforms.selected_id, settings.selected_object_id);
   glProgramUniform1i(scene_program, scene_uniforms.hovered_id, settings.hovered_object_id);
   glProgramUniform1i(scene_program, scene_uniforms.draft, settings.draft ? 1 : 0);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, scene_parameter_binding, _impl->parameter_buffer);
   for (std::size_t i = 0; i < _impl->image_textures.size(); ++i)
   {
      glBindTextureUnit(image_texture_unit + static_cast<GLuint>(i), _impl->image_textures[i]);
   }
   glBindFramebuffer(GL_FRAMEBUFFER, _impl->scene_framebuffer);
   glViewport(0, 0, scene_size.x, scene_size.y);
   glUseProgram(scene_program);
   glDrawArrays(GL_TRIANGLES, 0, fullscreen_triangle_vertices);

   _impl->pick_ready.place();

   // pass 2: scale to the viewport and draw the selection outline
   const auto composite_program = _impl->composite_program.id();
   const auto& composite_uniforms = _impl->composite_uniforms;
   glProgramUniform2f(composite_program, composite_uniforms.output_size, static_cast<float>(width), static_cast<float>(height));
   glProgramUniform1i(composite_program, composite_uniforms.selected_id, settings.selected_object_id);
   glBindTextureUnit(scene_color_unit, _impl->scene_color);
   glBindTextureUnit(scene_pick_unit, _impl->scene_pick);
   glBindFramebuffer(GL_FRAMEBUFFER, _impl->output_framebuffer);
   glViewport(0, 0, width, height);
   glUseProgram(composite_program);
   glDrawArrays(GL_TRIANGLES, 0, fullscreen_triangle_vertices);

   glUseProgram(0);
   glBindTextureUnit(scene_color_unit, 0);
   glBindTextureUnit(scene_pick_unit, 0);
   for (std::size_t i = 0; i < _impl->image_textures.size(); ++i)
   {
      glBindTextureUnit(image_texture_unit + static_cast<GLuint>(i), 0);
   }
   glBindFramebuffer(GL_FRAMEBUFFER, 0);
   glBindVertexArray(0);

   _impl->last_inverse_view_projection = inverse_view_projection;
   _impl->has_frame = true;
}

unsigned int ViewportRenderer::colorTexture() const
{
   return _impl->output_color;
}

std::optional<int> ViewportRenderer::pollHover(int x, int y) const
{
   if (!_impl->pick_ready.reached(false))
   {
      return std::nullopt;
   }
   return pickObject(x, y);
}

int ViewportRenderer::pickObject(int x, int y) const
{
   FrameTimer timer(&FrameTimings::pick);
   const auto pick = _impl->readPick(x, y);
   return static_cast<int>(std::lround(pick[0]));
}

std::optional<glm::vec3> ViewportRenderer::pickPosition(int x, int y) const
{
   const auto pick = _impl->readPick(x, y);
   const auto distance = pick[1];
   if (distance < 0.0f)
   {
      return std::nullopt;
   }

   // rebuild the ray of that scene pixel's centre exactly as the shader did
   const auto texel = _impl->sceneTexel(x, y);
   const glm::vec2 pixel_center = glm::vec2(texel) + glm::vec2(0.5f);
   const auto ndc = pixel_center / glm::vec2(_impl->scene_size) * 2.0f - 1.0f;
   const auto [origin, direction] = rayThrough(_impl->last_inverse_view_projection, ndc);
   return origin + direction * distance;
}
