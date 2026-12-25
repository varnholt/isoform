#pragma once
#include <future>
#include "core/remesh.h"
#include "core/revolvemesh.h"
#include "core/stopflag.h"
#include "editor/editorcontext.h"
#include "gpu/retopologyrun.h"
#include "gpu/volumesampler.h"

class RetopologyPanel
{
public:
   ~RetopologyPanel();
   void draw(EditorContext& context, VolumeSampler& sampler);
   bool busy() const
   {
      return _job.valid();
   }

private:
   using Result = RetopologyResult;
   using Outcome = std::expected<Result, std::string>;
   std::future<Outcome> _job;
   StopSource _stop;
   Result _result;
   std::string _status;
   int _id = -1, _revision = -1, _generation = -1;
   int _method = 4;
   int _segments = 32;
   float _deviation = 0.25f;
   int _budget = 8000, _passes = 2;
   bool _pieces = false;
   float _step = 0.5f, _angle = 40, _yaw = 0.35f, _pitch = 0.48f, _zoom = 1;
   glm::vec2 _pan{0.f};
   bool _overlay = true;
   float _opacity = 0.48f;
   bool _diagonals = false, _dirty = true;
   unsigned int _texture = 0;
   int _texture_size = 1024;  //!< the baked maps' size when exporting a textured asset
   void start(EditorContext&, VolumeSampler&);
   void preview();
   void save(EditorContext&);
   void exportAsset(EditorContext&);
};
