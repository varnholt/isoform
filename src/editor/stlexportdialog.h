#ifndef STLEXPORTDIALOG_H
#define STLEXPORTDIALOG_H

#include <filesystem>
#include <optional>
#include <string>

#include "core/backgroundjob.h"
#include "core/marchingtetrahedra.h"
#include "editor/editorcontext.h"
#include "gpu/volumesampler.h"

/// \brief Export > STL for 3D printing: size, resolution, and a watertight mesh in millimetres.
///
/// Sampling the distance grid runs on the GPU and so on the main thread; meshing, checking and writing
/// run on a worker thread while the dialog shows what is happening.
class StlExportDialog
{
public:
   /// \brief opens the dialog and measures the scene.
   void open(EditorContext& context, VolumeSampler& sampler);

   /// \brief draws the dialog when it is open and advances a running export.
   void draw(EditorContext& context, VolumeSampler& sampler);

   /// \brief returns a short progress text while an export runs, for the status bar.
   std::string progress() const;

   /// \brief returns true while an export runs.
   bool isBusy() const;

private:
   enum class Stage
   {
      Idle,
      Sampling,
      Meshing,
   };

   struct Result
   {
      std::size_t triangles = 0;
      double volume_mm3 = 0.0;
      bool watertight = false;
      std::string error;
   };

   void measure(EditorContext& context, VolumeSampler& sampler);
   void startExport(EditorContext& context, VolumeSampler& sampler);
   DistanceGrid gridLayout() const;

   bool _open = false;
   bool _request_popup = false;
   std::optional<Bounds> _bounds;
   std::string _measure_error;
   float _resolution_mm = 0.5f;
   Stage _stage = Stage::Idle;
   std::filesystem::path _target;
   BackgroundJob<Result> _work;
   std::optional<Result> _result;
};

#endif  // STLEXPORTDIALOG_H
