#include "gpu/viewportrenderer.h"
#include "core/workpieces.h"
#include "gpu/frametimings.h"
#include "gpu/glversion.h"
#include "gpu/gpufence.h"
#include "gpu/gpureadback.h"
#include "gpu/gputimer.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <glm/gtc/type_ptr.hpp>
#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <string_view>
#include <thread>
#include <utility>

#include "core/embeddedfiles.h"
#include "core/matcaps.h"
#include "core/retopology.h"
#include "core/scene.h"
#include "gpu/gl.h"
#include "gpu/image.h"
#include "gpu/imagetextures.h"
#include "gpu/latestshaderbuild.h"
#include "gpu/pathdenoiser.h"
#include "gpu/refinementmask.h"
#include "gpu/shaderprogram.h"
#include "gpu/texturepixels.h"
#include "gpu/volumetextures.h"

namespace
{

// NVIDIA's compiler inlines every function by default. For some programs that takes a minute or more (seven plain
// shapes: 28 s, or 71 s with group tables), and for a scene of a few hundred parts it once built a wrong program whose
// normals came out as NaN. Keeping function calls as calls avoids both at a cost in speed. Other drivers ignore the
// pragma. The volume and cell samplers leave it out: with it they ran much slower and, on the same driver, measured
// boxes that left parts of a model out.
// With inlining off, that compiler also gets the built-in step() wrong: the Steam Deck screen lost its stars, mountains
// and planet ring (#131). The scene code calls a plain replacement instead, under the same name.
// On the OpenGL 4.1 path the pragma is left out: there the same compiler builds wrong programs with it, which read the
// scene's buffer textures from inside called functions, and macOS ignores it anyway.
constexpr auto no_inlining = "#pragma optionNV(inline none)\n";
constexpr auto scene_glsl_header =
   "float scene_step(float edge, float x) { return x < edge ? 0.0 : 1.0; }\n"
   "vec2 scene_step(vec2 edge, vec2 x) { return vec2(scene_step(edge.x, x.x), scene_step(edge.y, x.y)); }\n"
   "vec3 scene_step(vec3 edge, vec3 x) { return vec3(scene_step(edge.xy, x.xy), scene_step(edge.z, x.z)); }\n"
   "vec4 scene_step(vec4 edge, vec4 x) { return vec4(scene_step(edge.xyz, x.xyz), scene_step(edge.w, x.w)); }\n"
   "vec2 scene_step(float edge, vec2 x) { return scene_step(vec2(edge), x); }\n"
   "vec3 scene_step(float edge, vec3 x) { return scene_step(vec3(edge), x); }\n"
   "vec4 scene_step(float edge, vec4 x) { return scene_step(vec4(edge), x); }\n"
   "#define step scene_step\n";

// #line restarts the line count for each part, so a line number in the compiler log is the line within that part.
// The source number names the part: 1 the generated scene code, 2 shading.glsl, 3 viewport.glsl, 4 bakeddistance.glsl,
// 5 printcheck.glsl
// (some drivers print the index of the source string instead, which is one higher)
constexpr auto scene_code_line = "#line 1 1\n";
constexpr auto baked_distance_line = "\n#line 1 4\n";
constexpr auto shading_line = "\n#line 1 2\n";
constexpr auto viewport_main_line = "\n#line 1 3\n";
constexpr float print_plate_margin_mm = 0.3f;  // surfaces this close above the plate rest on it
constexpr auto print_check_line = "\n#line 1 5\n";

constexpr GLint scene_parameter_binding = 0;
constexpr GLint shading_failure_binding = 1;
constexpr GLint cost_per_part_binding = 3;    // COST_VIEW scene code counts each part it computes here
constexpr unsigned cost_values_per_part = 2;  // calls and time, see CostPerPart in the generated code
constexpr int cost_time_shift = 6;            // the time is counted in units of 2^6 ticks (COST_TIME_SHIFT)
constexpr GLuint scene_color_unit = 0;
constexpr GLuint scene_pick_unit = 1;
constexpr GLuint matcap_unit = 0;       // the scene pass leaves the composite pass's units free; see viewport.glsl
constexpr GLuint first_color_unit = 1;  // the first sample, reused by later ones; see viewport.glsl
constexpr GLuint first_pick_unit = 12;
constexpr GLsizei fullscreen_triangle_vertices = 3;
constexpr int pick_channels = 4;

// Windows resets the graphics driver when one submission keeps the GPU busy for about two seconds, and a single
// frame of a big scene can take longer. The scene pass is drawn in bands of at most this many pixels, each flushed
// on its own, so every submission stays short.
constexpr int max_band_pixels = 1 << 16;

// High quality pictures keep the GPU busy for minutes, and some of their pixels cost a hundred times more than others.
// So do live pictures of a scene that turns out to be heavy, and nothing is known about a scene before its first
// picture. These are drawn in tiles that each wait for the GPU, as large as fits a short time, with a rest now and
// then: the desktop stays usable and no tile comes near the two seconds after which Windows resets the driver.
constexpr int tile_rows = 32;
constexpr int min_tile_width = 16;
constexpr std::size_t min_tile_pixels = 1024;  // fewer take as long: the GPU works on that many side by side
constexpr float work_ms = 200.0f;              // of drawing between two rests
constexpr auto rest = std::chrono::milliseconds(10);

// a live picture is drawn in bands without waiting once its slowest tile showed that no band takes longer than this
constexpr float max_band_ms = 100.0f;

// in the editor a heavy picture is drawn over many frames, about this long each, after a coarse one
constexpr float tiled_frame_ms = 60.0f;
constexpr float coarse_picture_ms = 400.0f;

// A still view keeps adding samples offset by a fraction of a pixel and averages them, which smooths edges. The first
// sample is a raymarch of the whole image; the later ones only of the pixels they can still change (RefinementMask).
constexpr int samples_per_pixel = 16;
constexpr float no_hit = -1.0f;

// When the camera stops, the first full-resolution image can cost the GPU hundreds of milliseconds up close. It is
// then drawn over several frames, about this long each, while the view keeps showing the reduced image (#123).
constexpr float spread_frame_ms = 20.0f;

// what a pick returns where nothing was hit, or before the first frame
constexpr std::array<GLfloat, pick_channels> empty_pick = {no_hit, no_hit, 0.0f, 0.0f};

// draws in tiles that each wait for the GPU, see tile_rows
class TimedTiles
{
public:
   void draw(const glm::ivec2& size)
   {
      restart();
      drawFor(size, std::numeric_limits<float>::max());
   }

   // the next drawFor() starts a new picture
   void restart()
   {
      _next = glm::ivec2(0);
      _picture_ms = 0.0f;
   }

   // goes on with the picture for about this long; returns true once it is complete
   bool drawFor(const glm::ivec2& size, float milliseconds)
   {
      const auto end_ms = _picture_ms + milliseconds;
      glEnable(GL_SCISSOR_TEST);
      while ((_next.y < size.y) && (_picture_ms < end_ms))
      {
         const auto columns = std::min(std::max(static_cast<int>(_pieces.size()) / tile_rows, min_tile_width), size.x - _next.x);
         drawColumns(_next.x, columns, _next.y, std::min(_next.y + tile_rows, size.y));
         _next.x += columns;
         if (_next.x >= size.x)
         {
            _next = {0, _next.y + tile_rows};
         }
      }
      glDisable(GL_SCISSOR_TEST);
      _underway = _next.y < size.y;
      return !_underway;
   }

   // whether the last picture still misses some tiles
   bool isUnderway() const
   {
      return _underway;
   }

   // the time the GPU spent on the current picture
   float pictureMs() const
   {
      return _picture_ms;
   }

   // the time a pixel took in the slowest tile so far
   float slowestMsPerPixel() const
   {
      return _slowest_ms_per_pixel;
   }

private:
   // draws one strip of a tile's height; the rows go in several steps where even the narrowest tile takes too long
   void drawColumns(int x, int columns, int first_row, int end_row)
   {
      for (auto y = first_row; y < end_row;)
      {
         const auto rows = std::clamp(static_cast<int>(_pieces.size()) / columns, 1, end_row - y);
         glScissor(x, y, columns, rows);
         const auto start = std::chrono::steady_clock::now();
         glDrawArrays(GL_TRIANGLES, 0, fullscreen_triangle_vertices);
         glFinish();
         const std::chrono::duration<float, std::milli> elapsed = std::chrono::steady_clock::now() - start;
         learn(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows), elapsed.count());
         y += rows;
      }
   }

   void learn(std::size_t pixels, float milliseconds)
   {
      _picture_ms += milliseconds;
      if (!_warmed_up)
      {
         _warmed_up = true;  // the driver may still have compiled the program for seconds during the first tile
         return;
      }
      _pieces.finished(pixels, milliseconds);
      constexpr float waiting_ms = 1.0f;  // a quicker tile's time is mostly the wait for the GPU
      if (milliseconds > waiting_ms)
      {
         _slowest_ms_per_pixel = std::max(_slowest_ms_per_pixel, milliseconds / static_cast<float>(pixels));
      }
      _worked_ms += milliseconds;
      if (_worked_ms >= work_ms)
      {
         std::this_thread::sleep_for(rest);
         _worked_ms = 0.0f;
      }
   }

   WorkPieces _pieces{{.least = min_tile_pixels, .first = min_tile_pixels, .most = max_band_pixels}};
   float _slowest_ms_per_pixel = 0.0f;
   float _worked_ms = 0.0f;
   bool _warmed_up = false;
   glm::ivec2 _next{0};  // the corner of the next tile
   float _picture_ms = 0.0f;
   bool _underway = false;
};

struct SceneUniforms
{
   GLint inverse_view_projection = -1;
   GLint resolution = -1;
   GLint show_grid = -1;
   GLint grid_spacing = -1;
   GLint backdrop_below = -1;
   GLint backdrop_above = -1;
   GLint grid_minor_color = -1;
   GLint grid_major_color = -1;
   GLint selected_id = -1;
   GLint hovered_id = -1;
   GLint draft = -1;
   GLint jitter = -1;
   GLint reuse_first = -1;
   GLint listed = -1;
   GLint hit_coarseness = -1;
   GLint matcap = -1;
   GLint matcap_tint = -1;
   GLint view_rotation = -1;
   GLint cost_stage = -1;
   GLint cost_parts = -1;
   GLint print_check = -1;
   GLint print_min_wall = -1;
   GLint print_overhang = -1;
   GLint print_plate_z = -1;
   GLint print_plate_margin = -1;
   GLint cost_sample_spacing = -1;
   GLint surface_check_mm = -1;
};

// kinds of live pictures whose cost differs a lot
constexpr std::size_t picture_kinds = 3;
std::size_t pictureKind(const ViewportSettings& settings)
{
   if (settings.print_check)
   {
      return 2;
   }
   return settings.draft ? 1 : 0;
}

// a scene program with the locations of its uniforms
struct SceneShader
{
   ShaderProgram program;
   SceneUniforms uniforms;
   std::string code;
   // the time a pixel took in the slowest tile of a picture, per kind of picture; unknown before the first one
   std::array<std::optional<float>, picture_kinds> slowest_ms_per_pixel;

   void take(ShaderProgram built, const std::string& built_code)
   {
      slowest_ms_per_pixel = {};
      program = std::move(built);
      uniforms.inverse_view_projection = program.uniformLocation("u_inverse_view_projection");
      uniforms.resolution = program.uniformLocation("u_resolution");
      uniforms.show_grid = program.uniformLocation("u_show_grid");
      uniforms.grid_spacing = program.uniformLocation("u_grid_spacing");
      uniforms.backdrop_below = program.uniformLocation("u_backdrop_below");
      uniforms.backdrop_above = program.uniformLocation("u_backdrop_above");
      uniforms.grid_minor_color = program.uniformLocation("u_grid_minor_color");
      uniforms.grid_major_color = program.uniformLocation("u_grid_major_color");
      uniforms.selected_id = program.uniformLocation("u_selected_id");
      uniforms.hovered_id = program.uniformLocation("u_hovered_id");
      uniforms.draft = program.uniformLocation("u_draft");
      uniforms.jitter = program.uniformLocation("u_jitter");
      uniforms.reuse_first = program.uniformLocation("u_reuse_first");
      uniforms.listed = program.uniformLocation("u_listed");
      uniforms.hit_coarseness = program.uniformLocation("u_hit_coarseness");
      uniforms.matcap = program.uniformLocation("u_matcap");
      uniforms.matcap_tint = program.uniformLocation("u_matcap_tint");
      uniforms.view_rotation = program.uniformLocation("u_view_rotation");
      uniforms.cost_stage = program.uniformLocation("u_cost_stage");
      uniforms.cost_parts = program.uniformLocation("u_cost_parts");
      uniforms.print_check = program.uniformLocation("u_print_check");
      uniforms.print_min_wall = program.uniformLocation("u_print_min_wall");
      uniforms.print_overhang = program.uniformLocation("u_print_overhang");
      uniforms.print_plate_z = program.uniformLocation("u_print_plate_z");
      uniforms.print_plate_margin = program.uniformLocation("u_print_plate_margin");
      uniforms.cost_sample_spacing = program.uniformLocation("u_cost_sample_spacing");
      uniforms.surface_check_mm = program.uniformLocation("u_surface_check_mm");
      code = built_code;
   }
};

void setColor(GLuint program, GLint location, const glm::vec3& color)
{
   glProgramUniform3f(program, location, color.r, color.g, color.b);
}

// splits the #extension lines at the start of some scene code from the rest. GLSL wants them before any code, so they
// go in front of the step() replacement (scene_glsl_header); the cost view's GPU clock needs one (#228).
std::pair<std::string_view, std::string_view> splitLeadingExtensions(std::string_view code)
{
   constexpr std::string_view extension_directive = "#extension";
   size_t end = 0;
   while (code.substr(end).starts_with(extension_directive))
   {
      const auto line_end = code.find('\n', end);
      end = (line_end == std::string_view::npos) ? code.size() : (line_end + 1);
   }
   return {code.substr(0, end), code.substr(end)};
}

// the opposite of packedDirection() in viewport.glsl
glm::vec3 unpackedDirection(float packed)
{
   const int steps = static_cast<int>(packed);
   const glm::vec2 folded = glm::vec2(steps / 4096, steps % 4096) / 4095.0f * 2.0f - 1.0f;
   glm::vec3 d(folded, 1.0f - std::abs(folded.x) - std::abs(folded.y));
   if (d.z < 0.0f)
   {
      d.x = std::copysign(1.0f - std::abs(folded.y), folded.x);
      d.y = std::copysign(1.0f - std::abs(folded.x), folded.y);
   }
   return glm::normalize(d);
}

// starts building the viewport program for some scene code
void startSceneBuildWith(
   ProgramBuild& build,
   const std::string& code,
   const char* main_file,
   bool inlined = false,
   const char* definitions = ""
)
{
   const auto [extensions, scene_code] = splitLeadingExtensions(code);
   const auto baked_distance = embeddedText("shaders/bakeddistance.glsl");
   const auto shading = embeddedText("shaders/shading.glsl");
   const auto print_check = embeddedText("shaders/printcheck.glsl");
   const auto viewport_main = embeddedText(main_file);
   const auto fullscreen = embeddedText("shaders/fullscreen.glsl");
   build.startGraphics(
      {glversion::glslHeader(), fullscreen},
      {glversion::glslHeader(),
       (glversion::isPortable() || inlined) ? "" : no_inlining,
       extensions,
       definitions,
       scene_glsl_header,
       scene_code_line,
       scene_code,
       baked_distance_line,
       baked_distance,
       shading_line,
       shading,
       print_check_line,
       print_check,
       viewport_main_line,
       viewport_main}
   );
}

void startSceneBuild(ProgramBuild& build, const std::string& code)
{
   startSceneBuildWith(build, code, "shaders/viewport.glsl");
}

// Builds the program that follows light paths. A picture takes long enough that a slower build pays off (five times
// faster paths), but not for very large scenes, where that build takes minutes and may come out wrong (see no_inlining).
bool buildPathProgram(ShaderProgram& program, const std::string& code, std::string& error)
{
   constexpr std::size_t max_inlined_code = 100000;
   ProgramBuild build;
   startSceneBuildWith(build, code, "shaders/pathtrace.glsl", code.size() < max_inlined_code);
   return build.finish(program, error);
}

// Builds the program that tells the noise removal which surface each pixel shows. It draws a few short passes, so the
// faster paths of inlined code gain nothing, and with inlining it met surfaces that are not there in a scene just below
// the limit above: the noise removal left grainy patches on the wall behind it.
bool buildPathFeatureProgram(ShaderProgram& program, const std::string& code, std::string& error)
{
   ProgramBuild build;
   startSceneBuildWith(build, code, "shaders/pathtrace.glsl", false, "#define PATH_FEATURES\n");
   return build.finish(program, error);
}

// the camera of pathtrace.glsl
void setPathCamera(const ShaderProgram& program, const glm::ivec2& size, const ViewportCamera& camera, const PathTraceSettings& settings)
{
   const auto id = program.id();
   const auto inverse_view_projection = glm::inverse(camera.projection * camera.view);
   glProgramUniformMatrix4fv(id, program.uniformLocation("u_inverse_view_projection"), 1, GL_FALSE, &inverse_view_projection[0][0]);
   glProgramUniform2f(id, program.uniformLocation("u_resolution"), static_cast<float>(size.x), static_cast<float>(size.y));
   glProgramUniform3f(id, program.uniformLocation("u_eye"), camera.position.x, camera.position.y, camera.position.z);
   glProgramUniform2f(id, program.uniformLocation("u_lens"), settings.lens_radius_mm, settings.focus_mm);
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

// returns element index of the base-b Halton sequence, a well spread value in 0..1
float halton(int index, int base)
{
   auto result = 0.0f;
   auto fraction = 1.0f;
   while (index > 0)
   {
      fraction /= static_cast<float>(base);
      result += fraction * static_cast<float>(index % base);
      index /= base;
   }
   return result;
}

// returns the offset of a sample from the pixel centre, in pixels; the first sample is the centre itself
glm::vec2 sampleOffset(int sample)
{
   if (sample == 0)
   {
      return glm::vec2(0.0f);
   }
   return {halton(sample, 2) - 0.5f, halton(sample, 3) - 0.5f};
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
   GLuint wire_depth = 0;
   glm::ivec2 output_size{0};

   glm::mat4 last_inverse_view_projection{1.0f};
   bool has_frame = false;
   TimedTiles tiles;  //!< the picture being drawn when the scene may be heavy
   GpuFence pick_ready;
   // A stationary pointer can otherwise force a synchronous read on every editor frame.
   mutable glm::ivec2 pick_texel{-1};
   mutable std::array<GLfloat, pick_channels> pick_value = empty_pick;

   unsigned revision_drawn = 0;
   ViewportSettings last_settings;
   int samples = 0;  //!< averaged into the scene colour since the view last changed
   bool refining = false;
   int spread_row = 0;         //!< the next row of a first image drawn over several frames; 0 when none is under way
   RefinementMask refinement;  //!< where samples after the first are drawn
};
}  // namespace

struct ViewportRenderer::Impl
{
   Output mode = Output::Viewport;
   using Images = std::vector<std::shared_ptr<const std::string>>;
   Images background_images;
   ImageTextures image_textures;
   /// \brief the sculpted objects' volumes the program in use reads (GeneratedScene::volumes)
   struct Volumes
   {
      std::vector<int> ids;
      std::vector<std::shared_ptr<const VoxelVolume>> volumes;
      std::vector<SculptSurfaceColors> colors;
      bool operator==(const Volumes&) const = default;
   };
   Volumes active_volumes, background_volumes;
   void useVolumes(const Volumes& volumes)
   {
      if (!(active_volumes == volumes))
      {
         active_volumes = volumes;
         ++revision;
      }
   }
   GLuint matcap_texture = 0;
   std::string matcap_loaded;  //!< the MatCap in matcap_texture
   /// \brief loads a built-in MatCap into matcap_texture unless it is there already; returns false for an unknown name
   bool loadMatcap(const std::string& name)
   {
      if (name == matcap_loaded)
      {
         return matcap_texture != 0;
      }
      deleteTexture(matcap_texture);
      matcap_loaded = name;
      const auto image = decodePixels(matcapImage(name));
      if (image.rgba.empty())
      {
         return false;
      }
      glCreateTextures(GL_TEXTURE_2D, 1, &matcap_texture);
      glTextureStorage2D(matcap_texture, 1, GL_SRGB8_ALPHA8, image.width, image.height);
      glTextureSubImage2D(matcap_texture, 0, 0, 0, image.width, image.height, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
      glTextureParameteri(matcap_texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTextureParameteri(matcap_texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      glTextureParameteri(matcap_texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTextureParameteri(matcap_texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      return true;
   }
   SceneShader scene_shader;         //!< the program in use; its parameters are in the parameter buffer
   std::vector<SceneShader> recent;  //!< inactive linked programs, oldest first
   void activate(SceneShader shader);
   bool reuse(const GeneratedScene& scene);
   ShaderProgram path_program;  //!< follows light paths, kept for the next picture of the same scene code
   std::string path_code;
   ShaderProgram feature_program;  //!< what the noise removal knows about each pixel (PATH_FEATURES in pathtrace.glsl)
   std::string feature_code;
   SceneShader grid_shader;  //!< draws only the grid while no scene program is ready
   LatestShaderBuild background{startSceneBuild};
   LatestShaderBuild draft{startSceneBuild, 0.0f};  //!< a quicker form of the scene being built, see requestDraft
   GeneratedScene draft_scene;                      //!< the scene the draft build is for
   bool draft_active = false;                       //!< the program in use is a draft
   std::vector<float> background_parameters;        //!< parameters for the code being built, uploaded when it is ready
   ShaderProgram composite_program;
   RefinementMask::Programs refinement_programs;
   ShaderProgram wire_program;
   GLuint wire_buffer = 0;
   GLsizei wire_count = 0;
   std::weak_ptr<const PolygonMesh> uploaded;
   void drawWire(const WireOverlay&, const glm::mat4&, const glm::mat4&, glm::ivec2);
   CompositeUniforms composite_uniforms;
   std::string failed_code;  //!< code of the last failed compile, so it is not retried every frame
   std::string compile_error;

   GLuint vertex_array = 0;
   GLuint parameter_buffer = 0;
   DistanceBake bake;                //!< the scene's stored distance field, filled by bakeDistances for the parameters in use
   GLuint cost_per_part_buffer = 0;  //!< see resetCostPerPart; 0 until asked for
   int cost_part_count = 0;
   GLuint shading_failure_buffer = 0;                  //!< the viewport shader's count of wrongly shaded pixels, for the program in use
   GpuReadback shading_failures_back{sizeof(GLuint)};  //!< the count, copied after a frame to be read without waiting
   double shading_pixels_back = 0.0;                   //!< shading_checked_pixels when that copy was queued
   GpuTimer scene_timer;                               //!< times the whole images (first samples)
   std::deque<SceneTiming> timed_images;
   std::deque<SceneTiming> tiled_images;   //!< drawn in timed tiles, so their time is known already               //!< what scene_timer
                                           //!< measures, oldest first; milliseconds filled by pollSceneTiming
   double shading_checked_pixels = 0.0;    //!< pixels drawn since the count was last cleared
   float full_detail_ms_per_pixel = 0.0f;  //!< from the last timed image that was not drafted; 0 until there is one
   float draft_ms_per_pixel = 0.0f;        //!< from the last timed draft image; 0 until there is one
   /// \brief returns what a pixel of a full-detail image is expected to cost the GPU, 0 when nothing was timed yet.
   float expectedMsPerPixel() const;

   std::array<ViewTargets, 4> views;
   int active_view = 0;
   ViewTargets& active();
   const ViewTargets& active() const;
   unsigned revision = 0;
   void select(int view);
   bool isRefining() const;

   bool compileScene(SceneShader& shader, const std::string& code, std::string& log);
   void resizeTargets(const glm::ivec2& scene, const glm::ivec2& output);
   void uploadParameters(const std::vector<float>& parameters);
   bool buildFeatureProgram(const std::string& code, std::string& error);
   void drawFeatures(
      const PathDenoiser& denoiser,
      const glm::ivec2& size,
      const ViewportCamera& camera,
      const PathTraceSettings& settings,
      TimedTiles& tiles
   );
   void clearShadingFailures();
   /// \brief draws the scene pass in bands from first_row on, at most max_rows (rounded up to whole bands).
   /// \return the row after the last one drawn; size.y once the image is complete
   int drawSceneBands(const glm::ivec2& size, int first_row, int max_rows);
   /// \brief whether a picture has to be drawn in timed tiles, because it is slow or nothing is known about it yet.
   bool mayBeHeavy(const std::optional<float>& slowest_ms_per_pixel) const;
   glm::ivec2 sceneTexel(int x, int y) const;
   std::array<GLfloat, pick_channels> readPick(int x, int y) const;
   void release();
};

ViewTargets& ViewportRenderer::Impl::active()
{
   return views[active_view];
}

const ViewTargets& ViewportRenderer::Impl::active() const
{
   return views[active_view];
}

void ViewportRenderer::Impl::activate(SceneShader shader)
{
   // Keep undo and redo cheap without retaining a program for every edit.
   constexpr std::size_t max_recent = 8;
   if (scene_shader.program.isValid())
   {
      if (recent.size() == max_recent)
      {
         recent.erase(recent.begin());
      }
      recent.push_back(std::move(scene_shader));
   }
   scene_shader = std::move(shader);
   clearShadingFailures();
}

void ViewportRenderer::Impl::clearShadingFailures()
{
   static const GLuint none = 0;
   glNamedBufferSubData(shading_failure_buffer, 0, sizeof(none), &none);
   shading_failures_back.drop();
   shading_checked_pixels = 0.0;
}

bool ViewportRenderer::tracePaths(
   const GeneratedScene& scene,
   const glm::ivec2& size,
   const ViewportCamera& camera,
   const PathTraceSettings& settings,
   std::vector<unsigned char>& pixels,
   std::string& error
)
{
   auto& program = _impl->path_program;
   if (!program.isValid() || (_impl->path_code != scene.code))
   {
      _impl->path_code.clear();
      if (!buildPathProgram(program, scene.code, error))
      {
         return false;
      }
      _impl->path_code = scene.code;
   }
   const auto denoise = settings.look.denoise && (settings.passes >= PathDenoiser::least_passes);
   PathDenoiser denoiser;
   if (denoise && (!_impl->buildFeatureProgram(scene.code, error) || !denoiser.initialize(size, error)))
   {
      return false;
   }
   auto light = createTexture(GL_RGBA32F, size.x, size.y, GL_NEAREST);
   auto picture = createTexture(GL_RGBA8, size.x, size.y, GL_NEAREST);
   GLuint framebuffer = 0;
   glCreateFramebuffers(1, &framebuffer);
   glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, light, 0);

   const auto id = program.id();
   setPathCamera(program, size, camera, settings);
   glProgramUniform1i(id, program.uniformLocation("u_bounces"), settings.bounces);
   // the noise removal compares even and odd passes, and every moment of a film picture gets each n-th pass
   const auto moments = std::max(static_cast<int>(settings.shutter_parameters.size()), 1);
   glProgramUniform1i(id, program.uniformLocation("u_series"), denoise ? (2 * moments) : moments);
   glProgramUniform1f(id, program.uniformLocation("u_exposure"), settings.look.exposure);
   glProgramUniform1f(id, program.uniformLocation("u_vignette"), settings.look.vignette);
   constexpr float mm_per_meter = 1000.0f;
   const glm::vec4 haze{settings.look.haze_color, settings.look.haze_per_meter / mm_per_meter};
   glProgramUniform4f(id, program.uniformLocation("u_haze"), haze.r, haze.g, haze.b, haze.a);
   glProgramUniform1f(id, program.uniformLocation("u_firefly_limit"), settings.firefly_limit);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, scene_parameter_binding, _impl->parameter_buffer);
   _impl->bake.bind();
   _impl->image_textures.bind();
   VolumeTextures::shared().bind(_impl->active_volumes.ids, _impl->active_volumes.volumes, _impl->active_volumes.colors);
   glBindVertexArray(_impl->vertex_array);
   glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
   glViewport(0, 0, size.x, size.y);
   glUseProgram(id);
   glProgramUniform1i(id, program.uniformLocation("u_resolve"), 0);
   glDisable(GL_DEPTH_TEST);
   glBlendFunci(0, GL_ONE, GL_ONE);
   constexpr auto max_flares = 8;  // MAX_FLARES in pathtrace.glsl
   const auto aspect = static_cast<float>(size.x) / static_cast<float>(size.y);
   auto flares = 0;
   for (const auto& flare : settings.look.flares)
   {
      const auto clip = camera.projection * camera.view * glm::vec4(flare.position, 1.0f);
      if ((clip.w <= 0.0f) || (flares == max_flares))
      {
         continue;
      }
      const auto view_direction = -glm::vec3(glm::transpose(camera.view)[2]);
      const auto facing =
         (flare.direction == glm::vec3(0.0f)) ? 1.0f : std::max(-glm::dot(glm::normalize(flare.direction), view_direction), 0.0f);
      const auto place = "u_flares[" + std::to_string(2 * flares) + "]";
      const auto color = "u_flares[" + std::to_string(2 * flares + 1) + "]";
      glProgramUniform4f(id, program.uniformLocation(place.c_str()), clip.x / clip.w * aspect, clip.y / clip.w, 0.0f, 0.0f);
      glProgramUniform4f(id, program.uniformLocation(color.c_str()), flare.color.r, flare.color.g, flare.color.b, flare.strength * facing);
      ++flares;
   }
   glProgramUniform1i(id, program.uniformLocation("u_flare_count"), flares);
   TimedTiles tiles;
   auto reset = false;
   for (auto pass = 0; (pass < settings.passes) && !reset; ++pass)
   {
      if (!settings.shutter_parameters.empty())
      {
         _impl->uploadParameters(settings.shutter_parameters[static_cast<std::size_t>(pass) % settings.shutter_parameters.size()]);
      }
      if (denoise)
      {
         glBindFramebuffer(GL_FRAMEBUFFER, denoiser.passFramebuffer());
         glUseProgram(id);
      }
      else if (pass == 1)
      {
         glEnable(GL_BLEND);  // the first pass replaces what the new texture held, the others add to it
      }
      glProgramUniform1i(id, program.uniformLocation("u_pass"), pass);
      tiles.draw(size);
      if (denoise)
      {
         denoiser.addPass(pass);
      }
      reset = glGetGraphicsResetStatus() != GL_NO_ERROR;
   }
   glDisable(GL_BLEND);
   auto finished_light = light;
   if (denoise && !reset)
   {
      _impl->drawFeatures(denoiser, size, camera, settings, tiles);
      finished_light = denoiser.filter(settings.look.exposure, [&] { tiles.draw(size); });
      glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
      glUseProgram(id);
   }

   glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, picture, 0);
   glProgramUniform1i(id, program.uniformLocation("u_resolve"), 1);
   glBindTextureUnit(0, finished_light);
   glDrawArrays(GL_TRIANGLES, 0, fullscreen_triangle_vertices);
   glBindTextureUnit(0, 0);
   pixels = readTextureRgba(picture, size.x, size.y);
   glUseProgram(0);
   glBindFramebuffer(GL_FRAMEBUFFER, 0);
   glBindVertexArray(0);
   glDeleteFramebuffers(1, &framebuffer);
   deleteTexture(light);
   deleteTexture(picture);
   if (reset || (glGetGraphicsResetStatus() != GL_NO_ERROR))
   {
      error = "the graphics driver was reset while following light paths";
      return false;
   }
   return true;
}

bool ViewportRenderer::Impl::buildFeatureProgram(const std::string& code, std::string& error)
{
   if (feature_program.isValid() && (feature_code == code))
   {
      return true;
   }
   feature_code.clear();
   if (!buildPathFeatureProgram(feature_program, code, error))
   {
      return false;
   }
   feature_code = code;
   return true;
}

void ViewportRenderer::Impl::drawFeatures(
   const PathDenoiser& denoiser,
   const glm::ivec2& size,
   const ViewportCamera& camera,
   const PathTraceSettings& settings,
   TimedTiles& tiles
)
{
   glBindFramebuffer(GL_FRAMEBUFFER, denoiser.featureFramebuffer());
   glViewport(0, 0, size.x, size.y);
   glUseProgram(feature_program.id());
   setPathCamera(feature_program, size, camera, settings);
   for (GLuint buffer = 0; buffer < 3; ++buffer)
   {
      glBlendFunci(buffer, GL_ONE, GL_ONE);
   }
   const auto& moments = settings.shutter_parameters;
   for (auto pass = 0; pass < PathDenoiser::feature_passes; ++pass)
   {
      if (!moments.empty())
      {
         uploadParameters(moments[static_cast<std::size_t>(pass) * moments.size() / PathDenoiser::feature_passes]);
      }
      if (pass == 1)
      {
         glEnable(GL_BLEND);
      }
      glProgramUniform1i(feature_program.id(), feature_program.uniformLocation("u_pass"), pass);
      tiles.draw(size);
   }
   glDisable(GL_BLEND);
}

bool ViewportRenderer::Impl::mayBeHeavy(const std::optional<float>& slowest_ms_per_pixel) const
{
   // the scene may have become slower since its slowest tile was timed, for example up close
   const auto ms_per_pixel = std::max(slowest_ms_per_pixel.value_or(0.0f), expectedMsPerPixel());
   return !slowest_ms_per_pixel || (ms_per_pixel * static_cast<float>(max_band_pixels) > max_band_ms);
}

int ViewportRenderer::Impl::drawSceneBands(const glm::ivec2& size, int first_row, int max_rows)
{
   const auto end_row = (max_rows >= size.y - first_row) ? size.y : (first_row + std::max(max_rows, 1));
   const auto band_rows = std::max(1, max_band_pixels / size.x);
   auto y = first_row;
   glEnable(GL_SCISSOR_TEST);
   for (; y < end_row; y += band_rows)
   {
      glScissor(0, y, size.x, std::min(band_rows, size.y - y));
      glDrawArrays(GL_TRIANGLES, 0, fullscreen_triangle_vertices);
      glFlush();
   }
   glDisable(GL_SCISSOR_TEST);
   return std::min(y, size.y);
}

bool ViewportRenderer::Impl::reuse(const GeneratedScene& scene)
{
   // The fallback grid already draws exactly the empty live scene. Keep it outside the LRU.
   if (grid_shader.program.isValid() && scene.code == grid_shader.code)
   {
      activate({});
   }
   else if (scene_shader.code != scene.code || !scene_shader.program.isValid())
   {
      const auto found = std::find_if(recent.begin(), recent.end(), [&](const SceneShader& shader) { return shader.code == scene.code; });
      if (found == recent.end())
      {
         return false;
      }
      auto shader = std::move(*found);
      recent.erase(found);
      activate(std::move(shader));
   }
   background.cancel();
   draft.cancel();
   draft_active = false;
   // Identical GLSL can describe different dimensions, transforms and materials.
   useVolumes({scene.volume_object_ids, scene.volumes, scene.surface_colors});
   image_textures.upload(scene.images);
   uploadParameters(scene.parameters);
   return true;
}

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
   ViewTargets& target = active();
   if (scene != target.scene_size)
   {
      deleteTexture(target.scene_color);
      deleteTexture(target.scene_pick);
      // linear filtering on the colour smooths the upscale while the user drags at reduced resolution. Half floats keep
      // the running average of many samples free of rounding steps; material balls are copied into 8-bit textures
      // and never refine, so they stay 8-bit
      const auto color_format = (mode == Output::Viewport) ? GL_RGBA16F : GL_RGBA8;
      target.scene_color = createTexture(color_format, scene.x, scene.y, GL_LINEAR);
      target.scene_pick = createTexture(GL_RGBA32F, scene.x, scene.y, GL_NEAREST);
      glNamedFramebufferTexture(target.scene_framebuffer, GL_COLOR_ATTACHMENT0, target.scene_color, 0);
      glNamedFramebufferTexture(target.scene_framebuffer, GL_COLOR_ATTACHMENT1, target.scene_pick, 0);
      if (mode == Output::Viewport)
      {
         target.refinement.resize(target.scene_framebuffer, scene);
      }
      target.scene_size = scene;
      target.has_frame = false;
   }

   if (output != target.output_size && mode == Output::Viewport)
   {
      deleteTexture(target.output_color);
      glNamedFramebufferTexture(target.output_framebuffer, GL_DEPTH_ATTACHMENT, 0, 0);
      deleteTexture(target.wire_depth);
      target.output_color = createTexture(GL_RGBA8, output.x, output.y, GL_LINEAR);
      glNamedFramebufferTexture(target.output_framebuffer, GL_COLOR_ATTACHMENT0, target.output_color, 0);
      target.output_size = output;
      target.has_frame = false;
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

glm::ivec2 ViewportRenderer::Impl::sceneTexel(int x, int y) const
{
   // viewport pixels have their origin top left, textures bottom left; the scene image may be smaller
   const ViewTargets& target = active();
   const auto flipped_y = target.output_size.y - 1 - y;
   return {x * target.scene_size.x / target.output_size.x, flipped_y * target.scene_size.y / target.output_size.y};
}

std::array<GLfloat, pick_channels> ViewportRenderer::Impl::readPick(int x, int y) const
{
   const ViewTargets& target = active();
   if (!target.has_frame || (x < 0) || (y < 0) || (x >= target.output_size.x) || (y >= target.output_size.y))
   {
      return empty_pick;
   }
   const auto texel = sceneTexel(x, y);
   if (texel == target.pick_texel)
   {
      return target.pick_value;
   }
   std::array<GLfloat, pick_channels> pick = empty_pick;
   glGetTextureSubImage(
      target.scene_pick, 0, texel.x, texel.y, 0, 1, 1, 1, GL_RGBA, GL_FLOAT, static_cast<GLsizei>(sizeof(pick)), pick.data()
   );
   target.pick_texel = texel;
   target.pick_value = pick;
   return pick;
}

void ViewportRenderer::Impl::select(int view)
{
   active_view = view;
   ViewTargets& target = active();
   if (target.scene_framebuffer == 0)
   {
      glCreateFramebuffers(1, &target.scene_framebuffer);
      if (mode == Output::Viewport)
      {
         glCreateFramebuffers(1, &target.output_framebuffer);
      }
      const std::array<GLenum, 2> scene_targets = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1};
      glNamedFramebufferDrawBuffers(target.scene_framebuffer, static_cast<GLsizei>(scene_targets.size()), scene_targets.data());
   }
}

float ViewportRenderer::Impl::expectedMsPerPixel() const
{
   // quick shading leaves out shadows and ambient occlusion; full detail costs a few times more
   constexpr float full_detail_per_draft = 4.0f;
   return (full_detail_ms_per_pixel > 0.0f) ? full_detail_ms_per_pixel : (full_detail_per_draft * draft_ms_per_pixel);
}

bool ViewportRenderer::Impl::isRefining() const
{
   return std::any_of(views.begin(), views.end(), [](const ViewTargets& view) { return view.refining; });
}

void ViewportRenderer::Impl::release()
{
   image_textures.upload({});
   deleteTexture(matcap_texture);
   matcap_loaded.clear();
   for (auto& target : views)
   {
      deleteTexture(target.scene_color);
      deleteTexture(target.scene_pick);
      deleteTexture(target.output_color);
      deleteTexture(target.wire_depth);
      target.refinement.release();
      if (target.scene_framebuffer)
      {
         glDeleteFramebuffers(1, &target.scene_framebuffer);
         target.scene_framebuffer = 0;
      }
      if (target.output_framebuffer)
      {
         glDeleteFramebuffers(1, &target.output_framebuffer);
         target.output_framebuffer = 0;
      }
   }
   if (parameter_buffer != 0)
   {
      glDeleteBuffers(1, &parameter_buffer);
   }
   if (cost_per_part_buffer != 0)
   {
      glDeleteBuffers(1, &cost_per_part_buffer);
      cost_per_part_buffer = 0;
      cost_part_count = 0;
   }
   if (shading_failure_buffer != 0)
   {
      glDeleteBuffers(1, &shading_failure_buffer);
   }
   glDeleteBuffers(1, &wire_buffer);
   wire_buffer = 0;
   uploaded.reset();
   if (vertex_array != 0)
   {
      glDeleteVertexArrays(1, &vertex_array);
   }
   parameter_buffer = 0;
   shading_failure_buffer = 0;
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

bool ViewportRenderer::initialize(std::string& error, bool background, Output output)
{
   if (!loadGlFunctions(error))
   {
      error = "OpenGL functions missing: " + error;
      return false;
   }

   // The worker context is only for drivers without native parallel compilation. With it, the driver
   // already builds in the background, and a blocking link query in a shared context could stall the
   // entire share group, including the UI thread.
   if (background && !hasParallelShaderCompile())
   {
      _impl->background.enableWorker();
   }
   glCreateVertexArrays(1, &_impl->vertex_array);
   glCreateBuffers(1, &_impl->parameter_buffer);
   glCreateBuffers(1, &_impl->shading_failure_buffer);
   glNamedBufferData(_impl->shading_failure_buffer, sizeof(GLuint), nullptr, GL_DYNAMIC_READ);
   _impl->clearShadingFailures();
   if (!_impl->bake.initialize(error))
   {
      return false;
   }
   _impl->mode = output;
   _impl->select(0);
   _impl->uploadParameters({});
   if (output == Output::MaterialBall)
   {
      // previews come one at a time, not in bursts of edits: waiting for requests to settle only delays them
      _impl->background.setSettleSeconds(0.0f);
      return true;
   }

   glCreateBuffers(1, &_impl->wire_buffer);
   if (!_impl->wire_program.buildGraphics(
          {glversion::glslHeader(), embeddedText("shaders/wirevertex.glsl")},
          {glversion::glslHeader(), embeddedText("shaders/wirefragment.glsl")},
          error
       ))
   {
      return false;
   }
   const auto fullscreen = embeddedText("shaders/fullscreen.glsl");
   const auto composite = embeddedText("shaders/viewportcomposite.glsl");
   if (!_impl->composite_program.buildGraphics({glversion::glslHeader(), fullscreen}, {glversion::glslHeader(), composite}, error))
   {
      return false;
   }
   if (!RefinementMask::buildPrograms(_impl->refinement_programs, error))
   {
      return false;
   }
   _impl->composite_uniforms.output_size = _impl->composite_program.uniformLocation("u_output_size");
   _impl->composite_uniforms.selected_id = _impl->composite_program.uniformLocation("u_selected_id");

   // until the editor hands over a scene, and while a new one builds without the old one, an empty one shows the grid
   auto empty_scene = generateSceneCode(Scene(), NodeLibrary(), ParameterBinding::Live);
   if (!_impl->compileScene(_impl->grid_shader, "#define GRID_ONLY\n" + empty_scene.code, error))
   {
      return false;
   }
   // Match requests by their generated source, without the renderer's private define.
   _impl->grid_shader.code = std::move(empty_scene.code);
   return true;
}

bool ViewportRenderer::setScene(const GeneratedScene& scene)
{
   if (_impl->reuse(scene))
   {
      return true;
   }
   _impl->background.cancel();
   if (scene.code == _impl->failed_code)
   {
      return false;
   }
   SceneShader shader;
   if (!_impl->compileScene(shader, scene.code, _impl->compile_error))
   {
      _impl->failed_code = scene.code;
      return false;
   }
   _impl->activate(std::move(shader));
   _impl->failed_code.clear();
   _impl->useVolumes({scene.volume_object_ids, scene.volumes, scene.surface_colors});
   _impl->image_textures.upload(scene.images);
   _impl->uploadParameters(scene.parameters);
   clearBakedDistances();
   return true;
}

bool ViewportRenderer::bakeDistances(const GeneratedScene& scene, const Bounds& box, std::string& error, bool wait, bool endless)
{
   if (glversion::isPortable())
   {
      return true;
   }
   if (!_impl->bake.bake(scene, box, wait, error, endless))
   {
      return false;
   }
   ++_impl->revision;
   return true;
}

void ViewportRenderer::clearBakedDistances()
{
   if (_impl->bake.isFilled())
   {
      ++_impl->revision;
      _impl->bake.clear();
   }
}

std::optional<DistanceBake::Statistics> ViewportRenderer::bakeStatistics() const
{
   if (!_impl->bake.isFilled())
   {
      return std::nullopt;
   }
   return _impl->bake.statistics();
}

bool ViewportRenderer::requestScene(const GeneratedScene& scene, bool keep_previous)
{
   if (_impl->reuse(scene))
   {
      return true;
   }
   if (!keep_previous)
   {
      ++_impl->revision;
      _impl->activate({});
      _impl->draft.cancel();
      _impl->draft_active = false;
   }
   if (scene.code == _impl->failed_code)
   {
      _impl->background.cancel();
      return false;
   }
   // the program in use keeps its own parameters until the new one is ready
   _impl->background.request(scene.code);
   _impl->background_images = scene.images;
   _impl->background_volumes = {scene.volume_object_ids, scene.volumes, scene.surface_colors};
   _impl->background_parameters = scene.parameters;
   return true;
}

void ViewportRenderer::requestDraft(const GeneratedScene& draft)
{
   if (!_impl->background.isBusy())
   {
      return;
   }
   _impl->draft_scene = draft;
   if (_impl->draft_active && (_impl->scene_shader.code == draft.code))
   {
      _impl->draft.cancel();
      _impl->useVolumes({draft.volume_object_ids, draft.volumes, draft.surface_colors});
      _impl->image_textures.upload(draft.images);
      _impl->uploadParameters(draft.parameters);
      return;
   }
   _impl->draft.request(draft.code);
}

std::optional<bool> ViewportRenderer::pollScene()
{
   auto result = _impl->background.poll();
   if (!result && _impl->background.isBusy())
   {
      // the draft stands in until the full program is ready; a draft that fails to build is simply not shown
      if (auto draft = _impl->draft.poll(); draft && draft->program.isValid() && (draft->code == _impl->draft_scene.code))
      {
         SceneShader shader;
         shader.take(std::move(draft->program), draft->code);
         _impl->activate(std::move(shader));
         _impl->draft_active = true;
         const auto& scene = _impl->draft_scene;
         _impl->useVolumes({scene.volume_object_ids, scene.volumes, scene.surface_colors});
         _impl->image_textures.upload(scene.images);
         _impl->uploadParameters(scene.parameters);
         return true;
      }
   }
   if (!result)
   {
      return std::nullopt;
   }
   _impl->draft.cancel();
   _impl->draft_active = false;
   if (!result->program.isValid())
   {
      _impl->failed_code = result->code;
      _impl->compile_error = result->log;
      return false;
   }
   SceneShader shader;
   shader.take(std::move(result->program), result->code);
   _impl->activate(std::move(shader));
   _impl->useVolumes(_impl->background_volumes);
   _impl->image_textures.upload(_impl->background_images);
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
      progress.showing_draft = _impl->draft_active;
      progress.handing_over = _impl->background.isHandingOver();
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
   ViewTargets& target = _impl->active();
   auto& shader = _impl->scene_shader.program.isValid() ? _impl->scene_shader : _impl->grid_shader;
   if ((width <= 0) || (height <= 0) || !shader.program.isValid())
   {
      return;
   }

   const auto scale = _impl->mode == Output::MaterialBall ? 1.0f : std::clamp(settings.resolution_scale, 0.0f, 1.0f);
   const glm::ivec2 output_size{width, height};
   const glm::ivec2 scene_size{
      std::max(1, static_cast<int>(std::lround(static_cast<float>(width) * scale))),
      std::max(1, static_cast<int>(std::lround(static_cast<float>(height) * scale)))
   };
   const auto inverse_view_projection = glm::inverse(camera.projection * camera.view);
   // only a still view at full resolution refines; a reduced image is about to be replaced anyway
   const bool may_refine = (_impl->mode == Output::Viewport) && (scale >= 1.0f);
   // the camera just stopped: the last image was drawn at reduced resolution while it moved, and the view still shows
   // it at the same size. The camera may have moved a last step in this frame.
   const bool camera_stopped =
      may_refine && target.has_frame && (target.last_settings.resolution_scale < 1.0f) && (target.output_size == output_size);
   _impl->resizeTargets(scene_size, output_size);

   const bool unchanged = target.has_frame && target.revision_drawn == _impl->revision && target.last_settings == settings &&
                          target.last_inverse_view_projection == inverse_view_projection;
   if (unchanged && !(may_refine && target.samples < samples_per_pixel))
   {
      target.refining = false;
      return;
   }
   target.samples = unchanged ? target.samples : 0;
   const auto sample = target.samples;
   // a first image that would hold up the frame is spread over several frames
   const bool continuing = unchanged && (target.spread_row > 0);
   target.spread_row = continuing ? target.spread_row : 0;
   auto& slowest_ms_per_pixel = shader.slowest_ms_per_pixel.at(pictureKind(settings));
   if (!unchanged)
   {
      target.tiles.restart();
   }
   const bool tiled = (unchanged && target.tiles.isUnderway()) || _impl->mayBeHeavy(slowest_ms_per_pixel);
   const auto ms_per_pixel = _impl->expectedMsPerPixel();
   const bool spread = (sample == 0) && (camera_stopped || continuing) && (ms_per_pixel > 0.0f);
   const auto spread_rows =
      spread ? static_cast<int>(spread_frame_ms / (ms_per_pixel * static_cast<float>(scene_size.x))) : std::numeric_limits<int>::max();
   target.refining = may_refine && (sample + 1 < samples_per_pixel);
   target.revision_drawn = _impl->revision;
   target.last_settings = settings;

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
   setColor(scene_program, scene_uniforms.backdrop_below, settings.colors.backdrop_below);
   setColor(scene_program, scene_uniforms.backdrop_above, settings.colors.backdrop_above);
   setColor(scene_program, scene_uniforms.grid_minor_color, settings.colors.grid_minor);
   setColor(scene_program, scene_uniforms.grid_major_color, settings.colors.grid_major);
   glProgramUniform1i(scene_program, scene_uniforms.selected_id, settings.selected_object_id);
   glProgramUniform1i(scene_program, scene_uniforms.hovered_id, settings.hovered_object_id);
   glProgramUniform1i(scene_program, scene_uniforms.draft, settings.draft ? 1 : 0);
   const auto matcap = !settings.matcap.empty() && _impl->loadMatcap(settings.matcap);
   glProgramUniform1i(scene_program, scene_uniforms.matcap, matcap ? 1 : 0);
   glProgramUniform1i(scene_program, scene_uniforms.matcap_tint, settings.matcap_tint ? 1 : 0);
   const glm::mat3 view_rotation(camera.view);
   glProgramUniformMatrix3fv(scene_program, scene_uniforms.view_rotation, 1, GL_FALSE, glm::value_ptr(view_rotation));
   glBindTextureUnit(matcap_unit, matcap ? _impl->matcap_texture : 0);
   const auto offset = sampleOffset(sample);
   glProgramUniform2f(scene_program, scene_uniforms.jitter, offset.x, offset.y);
   glProgramUniform1i(scene_program, scene_uniforms.reuse_first, (sample > 0) ? 1 : 0);
   // the last samples are shaded only for the pixels they can still change, listed side by side (see RefinementMask)
   const bool listed = (sample > 0) && target.refinement.isListed();
   glProgramUniform1i(scene_program, scene_uniforms.listed, listed ? 1 : 0);
   glProgramUniform1f(scene_program, scene_uniforms.hit_coarseness, std::min(1.0f / std::max(scale, 0.01f), 2.0f));
   glBindTextureUnit(first_color_unit, (sample > 0) ? target.refinement.firstColor() : 0);
   glBindTextureUnit(first_pick_unit, (sample > 0) ? target.refinement.firstPick() : 0);
   glProgramUniform1i(scene_program, scene_uniforms.cost_stage, settings.cost_stage);
   glProgramUniform1i(scene_program, scene_uniforms.cost_parts, settings.cost_parts ? 1 : 0);
   glProgramUniform1i(scene_program, scene_uniforms.print_check, settings.print_check ? 1 : 0);
   glProgramUniform1f(scene_program, scene_uniforms.print_min_wall, settings.print_min_wall_mm);
   glProgramUniform1f(scene_program, scene_uniforms.print_overhang, settings.print_overhang_degrees);
   glProgramUniform1f(scene_program, scene_uniforms.print_plate_z, settings.print_plate_z);
   glProgramUniform1f(scene_program, scene_uniforms.print_plate_margin, print_plate_margin_mm);
   glProgramUniform1f(scene_program, scene_uniforms.surface_check_mm, settings.surface_check_mm);
   const auto counts_parts = (_impl->cost_per_part_buffer != 0) && (settings.cost_sample_spacing > 0);
   glProgramUniform1i(scene_program, scene_uniforms.cost_sample_spacing, counts_parts ? settings.cost_sample_spacing : 0);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, cost_per_part_binding, _impl->cost_per_part_buffer);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, scene_parameter_binding, _impl->parameter_buffer);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, shading_failure_binding, _impl->shading_failure_buffer);
   _impl->bake.bind();
   if (listed)
   {
      target.refinement.bindList();
   }
   glBindFramebuffer(GL_FRAMEBUFFER, listed ? target.refinement.listedFramebuffer() : target.scene_framebuffer);
   glViewport(0, 0, scene_size.x, scene_size.y);
   _impl->image_textures.bind();
   VolumeTextures::shared().bind(_impl->active_volumes.ids, _impl->active_volumes.volumes, _impl->active_volumes.colors);
   glUseProgram(scene_program);
   if ((sample > 0) && !listed)
   {
      RefinementMask::begin(sample);
   }
   const bool timed = (sample == 0) && !spread && !tiled && _impl->scene_timer.begin();
   const auto first_row = target.spread_row;
   auto next_row = scene_size.y;
   if (tiled)
   {
      if (!target.tiles.isUnderway())
      {
         target.tiles.restart();
      }
      const auto frame_ms = (settings.over_several_frames && may_refine) ? tiled_frame_ms : std::numeric_limits<float>::max();
      const auto complete = target.tiles.drawFor(scene_size, frame_ms);
      slowest_ms_per_pixel = std::max(slowest_ms_per_pixel.value_or(0.0f), target.tiles.slowestMsPerPixel());
      if (complete && (sample == 0))
      {
         _impl->tiled_images.push_back({target.tiles.pictureMs(), scene_size.x * scene_size.y, settings.draft});
      }
      if (!complete)
      {
         next_row = first_row;
      }
   }
   else
   {
      next_row = _impl->drawSceneBands(scene_size, first_row, spread_rows);
   }
   if (timed)
   {
      _impl->scene_timer.end();
      _impl->timed_images.push_back({0.0f, scene_size.x * scene_size.y, settings.draft});
   }
   _impl->shading_checked_pixels += static_cast<double>(scene_size.x) * static_cast<double>(next_row - first_row);
   if (!_impl->shading_failures_back.isQueued())
   {
      glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
      glCopyNamedBufferSubData(_impl->shading_failure_buffer, _impl->shading_failures_back.buffer(), 0, 0, sizeof(GLuint));
      _impl->shading_failures_back.queued();
      _impl->shading_pixels_back = _impl->shading_checked_pixels;
   }
   if (next_row < scene_size.y)
   {
      // the rest of the image comes in the next frames; until then the view shows the last complete one
      target.spread_row = next_row;
      target.refining = true;
      target.last_inverse_view_projection = inverse_view_projection;
      target.has_frame = true;
      if ((sample > 0) && !listed)
      {
         RefinementMask::end();
      }
      glUseProgram(0);
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      glBindVertexArray(0);
      if ((sample == 0) && tiled && !unchanged && !camera_stopped)
      {
         // the view still shows something else, so a coarse picture comes first; the next frames draw the full one
         auto coarse = settings;
         const auto full_ms = slowest_ms_per_pixel.value_or(0.0f) * static_cast<float>(scene_size.x) * static_cast<float>(scene_size.y);
         coarse.resolution_scale = std::clamp(std::sqrt(coarse_picture_ms / std::max(full_ms, 1.0f)), 0.0625f, 0.5f);
         coarse.draft = true;
         render(width, height, camera, coarse, view);
         target.refining = true;
      }
      return;
   }
   target.spread_row = 0;
   if (sample > 0)
   {
      glBindTextureUnit(first_color_unit, 0);
      glBindTextureUnit(first_pick_unit, 0);
      if (listed)
      {
         target.refinement.resolve(_impl->refinement_programs, target.scene_framebuffer, sample);
      }
      else
      {
         RefinementMask::end();
      }
   }
   ++target.samples;
   if ((sample == 0) && target.refining)
   {
      target.refinement.mark(_impl->refinement_programs, target.scene_color, target.scene_pick);
   }
   else if (target.refining)
   {
      target.refinement.narrow(_impl->refinement_programs, target.scene_color, target.samples);
   }

   if (_impl->mode == Output::Viewport)
   {
      if (sample == 0)
      {
         target.pick_texel = glm::ivec2(-1);
         target.pick_ready.place();
      }

      // pass 2: scale to the viewport and draw the selection outline
      const auto composite_program = _impl->composite_program.id();
      const auto& composite_uniforms = _impl->composite_uniforms;
      glProgramUniform2f(composite_program, composite_uniforms.output_size, static_cast<float>(width), static_cast<float>(height));
      glProgramUniform1i(composite_program, composite_uniforms.selected_id, settings.selected_object_id);
      glBindTextureUnit(scene_color_unit, target.scene_color);
      glBindTextureUnit(scene_pick_unit, target.scene_pick);
      glBindFramebuffer(GL_FRAMEBUFFER, target.output_framebuffer);
      glViewport(0, 0, width, height);
      glUseProgram(composite_program);
      glDrawArrays(GL_TRIANGLES, 0, fullscreen_triangle_vertices);

      _impl->drawWire(settings.wire, camera.projection * camera.view, inverse_view_projection, output_size);
      glBindTextureUnit(scene_color_unit, 0);
      glBindTextureUnit(scene_pick_unit, 0);
   }
   glUseProgram(0);
   glBindFramebuffer(GL_FRAMEBUFFER, 0);
   glBindVertexArray(0);

   target.last_inverse_view_projection = inverse_view_projection;
   target.has_frame = true;
}

std::optional<float> ViewportRenderer::pollShadingFailures(bool wait)
{
   GLuint failures = 0;
   auto pixels = _impl->shading_checked_pixels;
   if (wait)
   {
      glGetNamedBufferSubData(_impl->shading_failure_buffer, 0, sizeof(failures), &failures);
   }
   else if (const auto* copy = _impl->shading_failures_back.poll())
   {
      std::memcpy(&failures, copy, sizeof(failures));
      pixels = _impl->shading_pixels_back;
   }
   else
   {
      return std::nullopt;
   }
   if (pixels <= 0.0)
   {
      return 0.0f;
   }
   return static_cast<float>(std::min(1.0, failures / pixels));
}

std::optional<SceneTiming> ViewportRenderer::pollSceneTiming()
{
   SceneTiming timing;
   if (!_impl->tiled_images.empty())
   {
      timing = _impl->tiled_images.front();
      _impl->tiled_images.pop_front();
   }
   else
   {
      const auto milliseconds = _impl->scene_timer.poll();
      if (!milliseconds || _impl->timed_images.empty())
      {
         return std::nullopt;
      }
      timing = _impl->timed_images.front();
      _impl->timed_images.pop_front();
      timing.milliseconds = *milliseconds;
   }
   if (timing.pixels > 0)
   {
      auto& ms_per_pixel = timing.draft ? _impl->draft_ms_per_pixel : _impl->full_detail_ms_per_pixel;
      ms_per_pixel = timing.milliseconds / static_cast<float>(timing.pixels);
   }
   return timing;
}

bool ViewportRenderer::isRefining() const
{
   return _impl->isRefining();
}

unsigned int ViewportRenderer::colorTexture() const
{
   const ViewTargets& target = _impl->active();
   return _impl->mode == Output::MaterialBall ? target.scene_color : target.output_color;
}

std::vector<SeenSurface> ViewportRenderer::seenSurfaces() const
{
   const ViewTargets& target = _impl->active();
   if (!target.has_frame)
   {
      return {};
   }
   const glm::ivec2 size = target.scene_size;
   std::vector<glm::vec4> picks(static_cast<std::size_t>(size.x) * size.y);
   glGetTextureImage(target.scene_pick, 0, GL_RGBA, GL_FLOAT, static_cast<GLsizei>(picks.size() * sizeof(glm::vec4)), picks.data());
   std::vector<SeenSurface> surfaces(picks.size());
   for (int y = 0; y < size.y; ++y)
   {
      const auto* row = &picks[static_cast<std::size_t>(size.y - 1 - y) * size.x];
      for (int x = 0; x < size.x; ++x)
      {
         if (row[x].x >= 0.0f)
         {
            surfaces[static_cast<std::size_t>(y) * size.x + x] = {static_cast<int>(std::lround(row[x].x)), unpackedDirection(row[x].w)};
         }
      }
   }
   return surfaces;
}

std::optional<int> ViewportRenderer::pollHover(int x, int y) const
{
   // a first image drawn over several frames has only part of its pick target yet
   if (_impl->active().spread_row > 0)
   {
      return std::nullopt;
   }
   if (!_impl->active().pick_ready.reached(false))
   {
      return std::nullopt;
   }
   return pickObject(x, y);
}

int ViewportRenderer::pickObject(int x, int y) const
{
   FrameTimer timer(FrameStage::Pick);
   const auto pick = _impl->readPick(x, y);
   return static_cast<int>(std::lround(pick[0]));
}

float ViewportRenderer::pickCost(int x, int y) const
{
   return _impl->readPick(x, y)[2];
}

float ViewportRenderer::pickPartCost(int x, int y) const
{
   return _impl->readPick(x, y)[3];
}

void ViewportRenderer::resetCostPerPart(int part_count)
{
   part_count = std::max(part_count, 1);
   const auto values = static_cast<std::size_t>(cost_values_per_part * part_count);
   if (part_count != _impl->cost_part_count)
   {
      if (_impl->cost_per_part_buffer != 0)
      {
         glDeleteBuffers(1, &_impl->cost_per_part_buffer);
      }
      glCreateBuffers(1, &_impl->cost_per_part_buffer);
      glNamedBufferData(_impl->cost_per_part_buffer, static_cast<GLsizeiptr>(values * sizeof(GLuint)), nullptr, GL_DYNAMIC_READ);
      _impl->cost_part_count = part_count;
   }
   const std::vector<GLuint> zeros(values, 0u);
   glNamedBufferSubData(_impl->cost_per_part_buffer, 0, static_cast<GLsizeiptr>(zeros.size() * sizeof(GLuint)), zeros.data());
}

std::vector<PartComputations> ViewportRenderer::readCostPerPart() const
{
   std::vector<GLuint> values(static_cast<std::size_t>(cost_values_per_part * _impl->cost_part_count), 0u);
   if (!values.empty())
   {
      glGetNamedBufferSubData(_impl->cost_per_part_buffer, 0, static_cast<GLsizeiptr>(values.size() * sizeof(GLuint)), values.data());
   }
   std::vector<PartComputations> parts(static_cast<std::size_t>(_impl->cost_part_count));
   for (auto i = 0u; i < parts.size(); ++i)
   {
      parts[i].calls = values[cost_values_per_part * i];
      parts[i].ticks = std::ldexp(static_cast<double>(values[cost_values_per_part * i + 1]), cost_time_shift);
   }
   return parts;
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
   const ViewTargets& target = _impl->active();
   const auto texel = _impl->sceneTexel(x, y);
   const glm::vec2 pixel_center = glm::vec2(texel) + glm::vec2(0.5f);
   const auto ndc = pixel_center / glm::vec2(target.scene_size) * 2.0f - 1.0f;
   const auto [origin, direction] = rayThrough(target.last_inverse_view_projection, ndc);
   return origin + direction * distance;
}

void ViewportRenderer::Impl::drawWire(const WireOverlay& wire, const glm::mat4& vp, const glm::mat4& inverse, glm::ivec2 size)
{
   if (!wire.mesh || wire.opacity <= 0 || wire.mesh->faces.empty())
   {
      return;
   }
   if (uploaded.lock() != wire.mesh)
   {
      std::vector<glm::vec4> vertices;
      vertices.reserve(wire.mesh->faces.size() * 6);
      for (const auto& face : wire.mesh->faces)
      {
         auto [a, b, c, d] = face.corners;
         for (auto index : {a, b, c})
         {
            vertices.emplace_back(wire.mesh->positions[index], face.quad() ? 0.f : 1.f);
         }
         // Both halves have the hidden diagonal opposite their second corner.
         if (face.quad())
         {
            for (auto index : {c, d, a})
            {
               vertices.emplace_back(wire.mesh->positions[index], 0.f);
            }
         }
      }
      glNamedBufferData(wire_buffer, vertices.size() * sizeof(glm::vec4), vertices.data(), GL_DYNAMIC_DRAW);
      wire_count = static_cast<GLsizei>(vertices.size());
      uploaded = wire.mesh;
   }
   const auto program = wire_program.id();
   glProgramUniformMatrix4fv(program, wire_program.uniformLocation("u_view_projection"), 1, GL_FALSE, glm::value_ptr(vp));
   glProgramUniformMatrix4fv(program, wire_program.uniformLocation("u_inverse"), 1, GL_FALSE, glm::value_ptr(inverse));
   glProgramUniform2f(program, wire_program.uniformLocation("u_size"), static_cast<float>(size.x), static_cast<float>(size.y));
   glProgramUniform1f(program, wire_program.uniformLocation("u_tolerance"), wire.tolerance);
   glProgramUniform1i(program, wire_program.uniformLocation("u_diagonals"), wire.diagonals);
   glProgramUniform1f(program, wire_program.uniformLocation("u_opacity"), wire.opacity);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, wire_buffer);
   glUseProgram(program);
   // The SDF tolerance accommodates coarse approximations but can exceed
   // the separation of two parts. Resolve occlusion on the actual mesh.
   ViewTargets& target = active();
   if (!target.wire_depth)
   {
      target.wire_depth = createTexture(GL_DEPTH_COMPONENT32F, size.x, size.y, GL_NEAREST);
      glNamedFramebufferTexture(target.output_framebuffer, GL_DEPTH_ATTACHMENT, target.wire_depth, 0);
   }
   glEnable(GL_DEPTH_TEST);
   glDepthFunc(GL_LESS);
   constexpr float farDepth = 1.f;
   glClearBufferfv(GL_DEPTH, 0, &farDepth);
   glColorMask(0, 0, 0, 0);
   const auto depth_only = wire_program.uniformLocation("u_depth_only");
   glProgramUniform1i(program, depth_only, 1);
   glDrawArrays(GL_TRIANGLES, 0, wire_count);
   glColorMask(1, 1, 1, 1);
   glDepthFunc(GL_EQUAL);
   glProgramUniform1i(program, depth_only, 0);
   glDrawArrays(GL_TRIANGLES, 0, wire_count);
   glDepthFunc(GL_LESS);
   glDisable(GL_DEPTH_TEST);
   glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
}
