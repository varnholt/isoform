#pragma once
#include <future>
#include "core/remesh.h"
#include "core/revolvemesh.h"
#include "editor/editorcontext.h"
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
   struct Result
   {
      std::shared_ptr<const PolygonMesh> mesh;
      size_t source = 0, quads = 0;
      std::vector<std::pair<int, PolygonMesh>> profiles;
      size_t sampledFaces = 0, sampledVertices = 0;
      void combine(PolygonMesh sampled);
      bool fallback = false;
      bool constrained = false;
      int segments = 0;
   };
   using Outcome = std::expected<Result, std::string>;
   std::future<Outcome> _job;
   std::stop_source _stop;
   Result _result;
   std::string _status;
   int _id = -1, _revision = -1, _generation = -1;
   int _method = 3;
   int _segments = 32;
   float _deviation = 0.25f;
   int _budget = 8000, _passes = 2;
   float _step = 0.5f, _angle = 40, _yaw = 0.35f, _pitch = 0.48f, _zoom = 1;
   glm::vec2 _pan{0.f};
   bool _overlay = true;
   float _opacity = 0.48f;
   bool _diagonals = false, _dirty = true;
   unsigned int _texture = 0;
   void start(EditorContext&, VolumeSampler&);
   void preview();
   void save(EditorContext&);
};
