#include "editor/stlexportdialog.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <chrono>
#include <cmath>
#include <cstdio>

#include "core/samplingregion.h"
#include "core/shadergenerator.h"
#include "core/stlwriter.h"
#include "editor/filedialog.h"
#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
const char* const popup_name = ICON_FA_PRINT "  Export STL for 3D Printing";
constexpr float dialog_width = 560.0f;
constexpr float min_resolution_mm = 0.02f;
constexpr float max_resolution_mm = 10.0f;
constexpr double bytes_per_megabyte = 1024.0 * 1024.0;
constexpr double cubic_mm_per_cm3 = 1000.0;
// Grids above this use more memory than most machines spare; the dialog warns, but still allows it.
constexpr double large_grid_megabytes = 2048.0;
// Bytes per sample for the grid plus a rough share for the mesh built from it.
constexpr double bytes_per_sample = 4.0;
}  // namespace

void StlExportDialog::open(EditorContext& context, VolumeSampler& sampler)
{
   _open = true;
   _request_popup = true;
   if (_stage == Stage::Idle)
   {
      _result.reset();
      measure(context, sampler);
   }
}

bool StlExportDialog::isBusy() const
{
   return _stage != Stage::Idle;
}

std::string StlExportDialog::progress() const
{
   switch (_stage)
   {
      case Stage::Sampling:
         return "STL export: sampling the shape on the GPU...";
      case Stage::Meshing:
         return "STL export: building and checking the mesh...";
      case Stage::Idle:
         break;
   }
   return {};
}

void StlExportDialog::measure(EditorContext& context, VolumeSampler& sampler)
{
   const Scene& scene = context.document.scene();
   _measure_error.clear();
   if (context.scene_bounds != nullptr)
   {
      _bounds = context.scene_bounds->sceneBounds();
      if (_bounds.has_value())
      {
         return;
      }
   }
   const GeneratedScene code = generateSceneCode(scene, context.library, ParameterBinding::Live, nullptr, GroupLayout::Unrolled);
   _bounds = sampler.findBounds(code, surfaceSearchBox(scene), _measure_error);
}

DistanceGrid StlExportDialog::gridLayout() const
{
   return _bounds.has_value() ? gridAround(*_bounds, _resolution_mm) : DistanceGrid();
}

void StlExportDialog::startExport(EditorContext& context, VolumeSampler& sampler)
{
   DistanceGrid grid = gridLayout();
   const GeneratedScene code =
      generateSceneCode(context.document.scene(), context.library, ParameterBinding::Live, nullptr, GroupLayout::Unrolled);
   std::string error;
   // the GPU measures the grid and the exact surface crossings here; building the mesh runs on a worker
   std::vector<dualcontouring::Crossing> crossings;
   std::vector<dualcontouring::GridEdge> edges;
   if (sampler.sample(code, grid, error))
   {
      edges = dualcontouring::crossingEdges(grid);
      sampler.measureCrossings(code, edges, crossings, error);
   }
   if (!error.empty())
   {
      _result = Result{0, 0.0, false, "Sampling failed: " + error};
      _stage = Stage::Idle;
      return;
   }
   const std::filesystem::path target = _target;
   _work = std::async(
      std::launch::async,
      [grid = std::move(grid), edges = std::move(edges), crossings = std::move(crossings), target]()
      {
         Result result;
         const Mesh mesh = dualcontouring::contour(grid, edges, crossings);
         result.triangles = mesh.triangleCount();
         result.volume_mm3 = mesh.volume();
         result.watertight = mesh.isWatertight();
         if (result.triangles == 0)
         {
            result.error = "The shape produced no triangles.";
            return result;
         }
         std::string write_error;
         if (!writeStl(target, mesh, write_error))
         {
            result.error = "Could not write the file: " + write_error;
         }
         return result;
      }
   );
   _stage = Stage::Meshing;
}

void StlExportDialog::draw(EditorContext& context, VolumeSampler& sampler)
{
   if (_stage == Stage::Sampling)
   {
      // The progress text was on screen for a frame; now the GPU work may block for a moment.
      startExport(context, sampler);
   }
   else if ((_stage == Stage::Meshing) && (_work.wait_for(std::chrono::seconds(0)) == std::future_status::ready))
   {
      _result = _work.get();
      _stage = Stage::Idle;
      if (!_result->error.empty())
      {
         context.log.add(LogWindow::Level::Error, "STL export: " + _result->error);
      }
   }

   if (_request_popup)
   {
      ImGui::OpenPopup(popup_name);
      _request_popup = false;
   }
   ImGui::SetNextWindowSize({theme::px(dialog_width), 0}, ImGuiCond_Appearing);
   if (!ImGui::BeginPopupModal(popup_name, &_open))
   {
      return;
   }
   const DisplayUnit unit = context.settings.display_unit;
   const bool busy = isBusy();

   widgets::sectionHeading("Size");
   if (_bounds.has_value())
   {
      const glm::vec3 extent = _bounds->max - _bounds->min;
      ImGui::Text(
         "%s  x  %s  x  %s",
         formatLength(extent.x, unit).c_str(),
         formatLength(extent.y, unit).c_str(),
         formatLength(extent.z, unit).c_str()
      );
      widgets::tooltip("Width (X) x depth (Y) x height (Z) of the visible objects, as the printer will see them");
   }
   else
   {
      ImGui::TextColored(theme::colors().warning, "%s", _measure_error.empty() ? "The scene is empty." : _measure_error.c_str());
   }
   ImGui::SameLine();
   ImGui::BeginDisabled(busy);
   if (ImGui::SmallButton(ICON_FA_ARROWS_ROTATE " Measure again"))
   {
      measure(context, sampler);
   }
   ImGui::EndDisabled();

   widgets::sectionHeading("Resolution");
   ImGui::BeginDisabled(busy);
   widgets::lengthField("Cell size", &_resolution_mm, 1, unit, min_resolution_mm, max_resolution_mm);
   ImGui::EndDisabled();
   widgets::tooltip("Distance between samples. Smaller is finer and slower; 0.2 mm matches a typical FDM layer.");
   const DistanceGrid grid = gridLayout();
   const double samples = sampleCount(grid);
   const double megabytes = samples * bytes_per_sample / bytes_per_megabyte;
   ImGui::TextColored(
      (megabytes > large_grid_megabytes) ? theme::colors().warning : theme::colors().text_dim,
      "Grid %d x %d x %d = %.1f million samples, about %.0f MB",
      grid.size.x,
      grid.size.y,
      grid.size.z,
      samples / 1.0e6,
      megabytes
   );

   ImGui::Spacing();
   ImGui::BeginDisabled(busy || !_bounds.has_value());
   if (ImGui::Button(ICON_FA_FILE_EXPORT "  Export..."))
   {
      if (const auto path = askForFileToSave(FileKind::PrintedMesh, L"model.stl"))
      {
         _target = *path;
         _result.reset();
         _stage = Stage::Sampling;
      }
   }
   ImGui::EndDisabled();
   ImGui::SameLine();
   if (ImGui::Button("Close"))
   {
      _open = false;
      ImGui::CloseCurrentPopup();
   }

   if (busy)
   {
      ImGui::TextColored(theme::colors().warning, "%s", progress().c_str());
   }
   else if (_result.has_value())
   {
      widgets::sectionHeading("Result");
      if (!_result->error.empty())
      {
         ImGui::TextColored(theme::colors().danger, "%s", _result->error.c_str());
      }
      ImGui::Text("Triangles: %zu", _result->triangles);
      ImGui::Text("Volume: %.2f cm\xc2\xb3", _result->volume_mm3 / cubic_mm_per_cm3);
      ImGui::Text("Watertight:");
      ImGui::SameLine();
      ImGui::TextColored(_result->watertight ? theme::colors().success : theme::colors().danger, "%s", _result->watertight ? "yes" : "no");
      if (!_result->watertight)
      {
         widgets::tooltip("Some edges are not shared by exactly two triangles. Slicers may repair it; a finer cell size often helps.");
      }
      if (_result->error.empty())
      {
         const std::u8string path = _target.u8string();
         ImGui::TextWrapped("Saved to %s", reinterpret_cast<const char*>(path.c_str()));
      }
   }
   ImGui::EndPopup();
}
