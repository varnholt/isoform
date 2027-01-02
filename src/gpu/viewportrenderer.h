#ifndef VIEWPORTRENDERER_H
#define VIEWPORTRENDERER_H

#include <cstdint>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/bounds.h"
#include "core/camerashot.h"
#include "core/shadergenerator.h"
#include "gpu/distancebake.h"
#include "gpu/viewportcolors.h"

/// \brief the camera a viewport frame is drawn with. Z is up, units are millimetres.
struct ViewportCamera
{
   glm::mat4 view{1.0f};
   glm::mat4 projection{1.0f};  //!< perspective or orthographic
   glm::vec3 position{0.0f};    //!< eye position; for orthographic views a point far behind the view plane
   bool orthographic = false;
};

/// \brief how a high quality picture is drawn, see ViewportRenderer::tracePaths.
struct PathTraceSettings
{
   int passes = 256;  //!< light paths per pixel; the grain halves with four times as many
   int bounces = 4;   //!< how often a path is thrown on after the first surface
   PictureLook look;
   float lens_radius_mm = 0.0f;  //!< see ShotCamera
   float focus_mm = 1000.0f;
   /// the scene's parameters at moments while the shutter is open, taken in turn; empty for a still scene
   std::vector<std::vector<float>> shutter_parameters;
   float firefly_limit = 12.0f;  //!< a single path counts as at most this bright
};

struct PolygonMesh;
struct WireOverlay
{
   std::shared_ptr<const PolygonMesh> mesh;
   float tolerance = 1.f;
   float opacity = 0.72f;
   bool diagonals = false;
   bool operator==(const WireOverlay&) const = default;
};

/// \brief what is drawn besides the model.
struct ViewportSettings
{
   bool operator==(const ViewportSettings&) const = default;
   WireOverlay wire;
   bool show_grid = true;
   float grid_spacing_mm = 10.0f;  //!< minor lines; every 10th line is drawn stronger
   ViewportColors colors;
   int selected_object_id = -1;    //!< this object gets a selection outline; -1 for none
   int hovered_object_id = -1;     //!< this object gets a faint highlight; -1 for none
   float resolution_scale = 1.0f;  //!< below 1 while the user drags, so the view stays fluid
   bool draft = false;             //!< quick shading: no shadows, no ambient occlusion, one extra glass hit
   std::string matcap;             //!< a built-in MatCap (see core/matcaps.h) colours every surface; empty for lit shading
   bool matcap_tint = false;       //!< MatCap display: tint the MatCap with each surface's material colour
   int cost_stage = -1;            //!< for scene code built with COST_VIEW: which evaluations to count, -1 for all
   bool cost_parts = false;        //!< COST_VIEW: colour by parts computed instead of scene evaluations
   int cost_sample_spacing = 0;    //!< COST_VIEW: every this many pixels add to the cost per part (see resetCostPerPart); 0 for none
   bool print_check = false;       //!< colour overhangs and thin walls (shaders/printcheck.glsl)
   float print_min_wall_mm = 0.8f;
   float print_overhang_degrees = 45.0f;  //!< from the vertical
   float print_plate_z = 0.0f;            //!< the build plate: the model's lowest point
   /// draws a slow picture piece by piece in as many render() calls as it takes (see isRefining), a coarse one first
   bool over_several_frames = false;
   float surface_check_mm = 10.0f;  //!< for scene code built with SURFACE_CHECK: the side of a checker square
};

/// \brief how often a part was computed for the cost view, and how long that took.
struct PartComputations
{
   std::uint32_t calls = 0;
   double ticks = 0.0;
};

/// \brief what a pixel shows of the model.
struct SeenSurface
{
   int object_id = -1;      //!< -1 for the background
   glm::vec3 normal{0.0f};  //!< as the camera sees it: x to the right, y up, z towards the camera
};

/// \brief how long the GPU took to draw a whole image (a first sample, not a smoothing one).
struct SceneTiming
{
   float milliseconds = 0.0f;
   int pixels = 0;      //!< of the raymarched image, at its resolution scale
   bool draft = false;  //!< drawn with ViewportSettings::draft
};

/// \brief how far a scene program building in the background has come.
struct SceneBuildProgress
{
   bool building = false;
   float seconds = 0.0f;                   //!< since the build was asked for, or since it started
   std::optional<float> expected_seconds;  //!< from an earlier build of a similar size
   bool showing_previous = false;          //!< the last scene is drawn until the new one is ready; otherwise only the grid
   bool showing_draft = false;             //!< a quick draft of the new scene is drawn until the full program is ready
   bool handing_over = false;              //!< the graphics driver finishes the program in the next frame, which then waits for it
};

/// share of wrongly shaded pixels above which a scene counts as broken: a few stray pixels (a ray starting inside a
/// part, say) stay below it, a wrongly compiled program fails on most of the model
constexpr float broken_shading_share = 0.01f;

/// \brief draws the scene by raymarching its generated code into an offscreen image the editor shows.
class ViewportRenderer
{
public:
   ViewportRenderer();
   ~ViewportRenderer();

   enum class Output
   {
      Viewport,
      MaterialBall  //!< full resolution, no fallback grid or selection outline
   };

   /// \brief creates the GL objects; needs a current OpenGL 4.5 context.
   bool initialize(std::string& error, bool background = false, Output output = Output::Viewport);

   /// \brief takes the scene code (Live binding). Recompiles only when the code changed; otherwise uploads the parameters.
   /// \return false when the shader does not compile; the last good shader stays in use
   bool setScene(const GeneratedScene& scene);

   /// \brief takes the scene code like setScene but never waits for the driver: new code is built in the background
   /// (see LatestShaderBuild) while the last program keeps drawing with its own parameters. Call pollScene() every frame.
   /// \param keep_previous false draws only the grid until the new program is ready, e.g. after opening another file
   /// \return false when this code already failed to compile (see compileError); it is not built again
   bool requestScene(const GeneratedScene& scene, bool keep_previous);

   /// \brief while a program builds in the background (requestScene), also builds a quicker draft of the same scene and
   /// draws it until the full program is ready. Ignored when nothing builds. The draft follows the latest call: its
   /// values are uploaded when its code is the one drawn already.
   void requestDraft(const GeneratedScene& draft);

   /// \brief moves the background build along and switches to its program once it is ready.
   /// \return true or false when a build finished in this call, false meaning it failed (see compileError)
   std::optional<bool> pollScene();

   /// \brief returns whether a program builds in the background, and for how long.
   SceneBuildProgress sceneBuildProgress() const;

   /// \brief stores the distance field of the scene in use (its code and parameters as given to setScene) inside box,
   /// so rays read it far from surfaces instead of computing the scene. Waits for the GPU. A new scene or new
   /// parameters forget it again.
   /// \param wait false: returns false with an empty error while the bake program still compiles in the background
   /// \param endless the scene goes on outside the box (ground planes, endless tunnels), so rays compute it there
   /// On the OpenGL 4.1 path it stores nothing and returns true: storing needs compute shaders, and rays then always
   /// compute the scene, which looks the same and is only slower.
   bool bakeDistances(const GeneratedScene& scene, const Bounds& box, std::string& error, bool wait = true, bool endless = false);

   /// \brief forgets the stored distance field; rays compute the scene everywhere again.
   void clearBakedDistances();

   /// \brief returns the numbers of the stored distance field, if there is one.
   std::optional<DistanceBake::Statistics> bakeStatistics() const;

   /// \brief returns the compiler log of the last failed compile, empty when the shader is fine.
   const std::string& compileError() const;

   /// \brief draws a high quality picture of the scene in use by following light paths (shaders/pathtrace.glsl).
   /// Waits for the GPU. Glowing surfaces light the scene.
   /// \param scene the scene as given to setScene
   /// \param pixels receives 8-bit RGBA rows from the bottom up
   bool tracePaths(
      const GeneratedScene& scene,
      const glm::ivec2& size,
      const ViewportCamera& camera,
      const PathTraceSettings& settings,
      std::vector<unsigned char>& pixels,
      std::string& error
   );

   /// \brief draws one frame at the given size in pixels.
   void render(int width, int height, const ViewportCamera& camera, const ViewportSettings& settings, int view = 0);

   /// \brief returns the oldest measurement of a whole image the GPU has finished, once; measurements arrive a few frames
   /// after the image was drawn.
   std::optional<SceneTiming> pollSceneTiming();

   /// \brief returns whether a still view is still being smoothed: drawing it again with the same camera and settings
   /// adds another sample, so the caller keeps drawing frames until this is false.
   bool isRefining() const;

   /// \brief returns the share (0..1) of the pixels drawn since the scene program last changed whose shading came out
   /// NaN or infinite; such pixels show magenta. A program the driver compiled wrongly fails on most of the model, and
   /// the GL reports nothing then, so callers check this against broken_shading_share to tell the user.
   /// \param wait waits for the frames drawn so far; otherwise returns the count of a frame or two ago, or no value
   /// until the GPU got that far
   std::optional<float> pollShadingFailures(bool wait);

   /// \brief returns the GL texture holding the last frame, for ImGui::Image (origin bottom left).
   unsigned int colorTexture() const;

   /// \brief returns what every pixel of the last frame shows, rows from the top down. Waits for the GPU.
   std::vector<SeenSurface> seenSurfaces() const;

   /// \brief returns the object id under a pixel of the last frame (origin top left, in viewport pixels), or -1.
   int pickObject(int x, int y) const;

   /// \brief returns how often the scene was evaluated for a pixel of the last frame (origin top left), for scene code
   /// built with COST_VIEW; 0 otherwise.
   float pickCost(int x, int y) const;

   /// \brief returns how many parts were computed for a pixel of the last frame (origin top left), for COST_VIEW code.
   float pickPartCost(int x, int y) const;

   /// \brief zeroes the cost per part, counted by COST_VIEW code for object ids below part_count.
   void resetCostPerPart(int part_count);

   /// \brief returns, by object id, how often each part was computed over the sampled pixels since resetCostPerPart and
   /// the GPU time it took, in clock ticks (relative: only shares between parts mean something).
   std::vector<PartComputations> readCostPerPart() const;

   /// Returns no value while this view is still drawing its pick target.
   std::optional<int> pollHover(int x, int y) const;

   /// \brief returns the world position of the surface under a pixel of the last frame, if the ray hit something.
   std::optional<glm::vec3> pickPosition(int x, int y) const;

private:
   struct Impl;
   Impl* _impl = nullptr;
};

#endif  // VIEWPORTRENDERER_H
