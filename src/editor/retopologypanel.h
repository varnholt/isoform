#pragma once
#include "core/backgroundjob.h"
#include "core/remesh.h"
#include "core/revolvemesh.h"
#include "editor/editorcontext.h"
#include "gpu/retopologyrun.h"
#include "gpu/volumesampler.h"
#ifdef HAVE_ASSET_MODULE
#include "asset/autounwrap.h"
#endif
#include <optional>

class RetopologyPanel
{
public:
   ~RetopologyPanel();
   void draw(EditorContext& context, VolumeSampler& sampler);
   /// \brief returns true while the job runs, and for the frame after it finished: the viewport is drawn before this
   /// panel, so the new overlay shows only then, and the editor must not go idle on a frame without it.
   /// \brief generates the mesh of the primary selection as soon as the panel can, as if Generate were pressed; for
   /// scripted runs.
   void requestGenerate()
   {
      _generate_requested = true;
   }
   bool busy() const
   {
      return _job.isRunning() || _new_result_unseen;
   }

private:
   using Result = RetopologyResult;
   using Outcome = std::expected<Result, std::string>;
   BackgroundJob<Outcome> _job;
   Result _result;
   std::string _status;
   int _id = -1, _revision = -1, _generation = -1;
   RetopologyMethod _method = RetopologyMethod::QuadRemesh;
   int _segments = 0;  // 0: by size
   float _deviation = 0.25f;
   int _budget = 8000, _passes = 2;                       // budget 0: sized by the tolerance with one mesh per object, otherwise 8000
   float _tolerance = 1.0f;                               // percent of each object's size
   bool _pieces = true, _weld = false, _combine = false;  //!< one mesh per object by default, as a game asset wants
   float _step = 0.5f, _angle = 40, _yaw = 0.35f, _pitch = 0.48f, _zoom = 1;
   glm::vec2 _pan{0.f};
   bool _overlay = true;
   float _opacity = 0.48f;
   bool _diagonals = false, _dirty = true;
   bool _generate_requested = false;
   bool _new_result_unseen = false;  //!< a result arrived this frame and the viewport has not drawn its overlay yet
   unsigned int _texture = 0;
   int _texture_size = 1024;  //!< the baked maps' size when exporting a textured asset
#ifdef HAVE_ASSET_MODULE
   std::optional<AutoUnwrapResult> _layout;  //!< Auto Unwrap of the current result; exports bake into it
   unsigned int _layout_texture = 0;         //!< the layout coloured by stretch, for the UV layout view
   int _layout_size = 0;                     //!< the map size the layout was packed for
   void autoUnwrap(EditorContext&);
   void drawLayout();
   /// what would spoil a bake into the layout, as a sentence to append to the status; empty when it bakes cleanly
   static std::string layoutWarning(const AutoUnwrapResult& layout);
#endif
   void start(EditorContext&, VolumeSampler&);
   void preview();
   void save(EditorContext&);
   void exportAsset(EditorContext&);
};
