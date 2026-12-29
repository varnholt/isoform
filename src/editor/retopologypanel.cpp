#include "editor/retopologypanel.h"
#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <glm/glm.hpp>
#include <utility>
#include "editor/filedialog.h"
#ifdef HAVE_ASSET_MODULE
#include "asset/assetexport.h"
#include "asset/uvlayoutimage.h"
#endif
#include "gpu/gl.h"
#include "gpu/scenebounds.h"

namespace
{
constexpr int side = 640;
// pixels of the UV layout view's image
constexpr int uv_layout_view_size = 512;
using V = glm::vec3;
using P = glm::vec2;

// A depth buffer hides rear edges. Only draw the shared diagonal when
// inspecting the triangles that an engine would render.
void raster(std::vector<unsigned>& pixels, std::vector<float>& depth, V a, V b, V c, bool diagonal, bool triangle)
{
   auto cross = [](P u, P v) { return u.x * v.y - u.y * v.x; };
   const float area = cross(b - a, c - a);
   if (std::abs(area) < 1e-5f)
   {
      return;
   }
   const P lo = glm::max(P(0), P(glm::min(a, glm::min(b, c))));
   const P hi = glm::min(P(side - 1), P(glm::max(a, glm::max(b, c))));
   const V altitude = std::abs(area) / V(glm::length(P(c - b)), glm::length(P(a - c)), glm::length(P(b - a)));
   const float light = 0.38f + 0.62f * std::abs(glm::dot(glm::normalize(glm::cross(b - a, c - a)), V(-0.4f, 0.5f, 0.76f)));
   const unsigned fill = triangle ? IM_COL32(int(234 * light), int(162 * light), int(86 * light), 255)
                                  : IM_COL32(int(83 * light), int(183 * light), int(192 * light), 255);
   for (int y = int(lo.y); y <= hi.y; y++)
   {
      for (int x = int(lo.x); x <= hi.x; x++)
      {
         P q(x + 0.5f, y + 0.5f);
         const float u = cross(P(b) - q, P(c) - q) / area, v = cross(P(c) - q, P(a) - q) / area, w = 1 - u - v;
         if (u < 0 || v < 0 || w < 0)
         {
            continue;
         }
         float z = u * a.z + v * b.z + w * c.z;
         const int i = y * side + x;
         if (z <= depth[i])
         {
            continue;
         }
         depth[i] = z;
         bool edge = u * altitude.x < 0.7f || w * altitude.z < 0.7f || (diagonal && v * altitude.y < 0.7f);
         pixels[i] = edge ? IM_COL32(12, 23, 31, 255) : fill;
      }
   }
}
}  // namespace

RetopologyPanel::~RetopologyPanel()
{
#ifdef HAVE_ASSET_MODULE
   if (_layout_texture != 0)
   {
      glDeleteTextures(1, &_layout_texture);
   }
#endif
   _job.requestStop();
   if (_texture)
   {
      glDeleteTextures(1, &_texture);
   }
}

void RetopologyPanel::preview()
{
   const float size = std::min(ImGui::GetContentRegionAvail().x, 520.f);
   if (size < 1)
   {
      return;
   }
   if (!_texture)
   {
      glCreateTextures(GL_TEXTURE_2D, 1, &_texture);
      glTextureStorage2D(_texture, 1, GL_RGBA8, side, side);
      glTextureParameteri(_texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTextureParameteri(_texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
   }
   ImGui::InvisibleButton("##orbit", {size, size});
   if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0))
   {
      auto delta = ImGui::GetIO().MouseDelta;
      if (ImGui::GetIO().KeyShift)
      {
         _pan += P(delta.x, delta.y) * (side / size);
      }
      else
      {
         _yaw += delta.x * 0.012f;
         _pitch = std::clamp(_pitch + delta.y * 0.012f, -1.56f, 1.56f);
      }
      _dirty = true;
   }
   if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0))
   {
      _pan = P(0);
      _zoom = 1;
      _pitch = 0.48f;
      _yaw = 0.35f;
      _dirty = true;
   }
   if (_dirty)
   {
      const auto& m = *_result.mesh;
      V lo = m.positions.front(), hi = lo;
      for (auto p : m.positions)
      {
         lo = glm::min(lo, p);
         hi = glm::max(hi, p);
      }
      const V right(std::cos(_yaw), std::sin(_yaw), 0);
      const V toward(right.y * std::cos(_pitch), -right.x * std::cos(_pitch), std::sin(_pitch));
      const V up = glm::cross(toward, right);
      const float scale = side * 0.91f * _zoom / std::max(0.0001f, glm::length(hi - lo));
      std::vector<V> projected;
      projected.reserve(m.positions.size());
      for (auto p : m.positions)
      {
         const V d = (p - (lo + hi) * 0.5f) * scale;
         projected.emplace_back(side / 2 + _pan.x + glm::dot(d, right), side / 2 + _pan.y - glm::dot(d, up), glm::dot(d, toward));
      }
      std::vector<unsigned> pixels(side * side, IM_COL32(25, 32, 41, 255));
      std::vector<float> depth(side * side, -1e20f);
      for (const auto& f : m.faces)
      {
         auto [a, b, c, d] = f.corners;
         raster(pixels, depth, projected[a], projected[b], projected[c], _diagonals || !f.quad(), !f.quad());
         if (f.quad())
         {
            raster(pixels, depth, projected[c], projected[d], projected[a], _diagonals, false);
         }
      }
      glTextureSubImage2D(_texture, 0, 0, 0, side, side, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
      _dirty = false;
   }
   ImGui::GetWindowDrawList()->AddImage(static_cast<ImTextureID>(_texture), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
}

void RetopologyPanel::start(EditorContext& context, VolumeSampler& sampler)
{
   auto& doc = context.document;
#ifdef HAVE_ASSET_MODULE
   _layout.reset();  // a new mesh needs a new layout
#endif
   if (_id != doc.primary() || _generation != doc.generation())
   {
      _pan = P(0);
      _zoom = 1;
   }
   _id = doc.primary();
   _revision = doc.revision();
   _generation = doc.generation();
   _result = {};
   _status.clear();
   _dirty = true;
   const RetopologyOptions options{
      .method = _method,
      .segments = _segments,
      .deviation = _deviation,
      .cell_size = _step,
      .budget = static_cast<size_t>(_budget),
      .tolerance = _tolerance,
      .crease = _angle,
      .passes = _passes,
      .separate_pieces = _pieces,
      .weld_pieces = _pieces && _weld,
      .combine_materials = _pieces && _combine,
   };
   auto bounds = context.scene_bounds ? context.scene_bounds->boundsOf(_id) : std::nullopt;
   auto prepared = prepareRetopology(doc.scene(), context.library, _id, options, sampler, bounds);
   if (!prepared)
   {
      _status = prepared.error();
      return;
   }
   if (auto* finished = std::get_if<RetopologyResult>(&*prepared))
   {
      _result = std::move(*finished);
      return;
   }
   _job.start([job = std::get<RetopologyJob>(std::move(*prepared))](StopToken token) mutable
              { return runRetopology(std::move(job), token); });
}

void RetopologyPanel::save(EditorContext& context)
{
   auto path = askForFileToSave(FileKind::Obj, L"retopology.obj");
   if (!path)
   {
      return;
   }
   auto mtl = *path;
   mtl.replace_extension(".mtl");
   if (path->extension() != ".obj")
   {
      _status = "Choose a .obj filename.";
      return;
   }
   if (std::filesystem::exists(mtl))
   {
      _status = "A matching MTL already exists. Choose a new name.";
      return;
   }
   const auto saved = saveObjWithMaterials(*path, context.document.scene(), context.library, _result.parts(_id));
   _status = saved ? "Saved OBJ and MTL." : saved.error();
}

void RetopologyPanel::exportAsset(EditorContext& context)
{
#ifdef HAVE_ASSET_MODULE
   const auto* part = context.document.scene().find(_id);
   const std::string name = part ? part->name : std::string("asset");
   auto path = askForFileToSave(FileKind::TexturedAsset, std::filesystem::path(name + ".glb").wstring());
   if (!path)
   {
      return;
   }
   const auto started = std::chrono::steady_clock::now();
   if (_layout && (_layout->rects.empty() || (_layout_size != _texture_size)))
   {
      autoUnwrap(context);
   }
   const auto summary = exportTexturedAsset(
      context.document.scene(), context.library, _id, _result, _texture_size, *path, _layout ? &_layout->mesh : nullptr
   );
   if (!summary)
   {
      _status = "Could not export the asset: " + summary.error();
      context.log.add(LogWindow::Level::Error, _status);
      return;
   }
   const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
   _status = "Exported " + path->filename().string() + ": " + std::to_string(summary->triangles) + " triangles, " +
             std::to_string(summary->chart_count) + " UV pieces, " + std::to_string(_texture_size) + " px maps.";
   const auto warning = _layout ? layoutWarning(*_layout) : std::string{};
   context.log.add(
      warning.empty() ? LogWindow::Level::Info : LogWindow::Level::Error,
      _status + " (" + std::to_string(static_cast<int>(seconds + 0.5)) + " s)" + warning
   );
   _status += warning;
   for (const auto& bake_warning : summary->warnings)
   {
      context.log.add(LogWindow::Level::Error, "Asset export: " + bake_warning);
   }
   if (!summary->warnings.empty())
   {
      _status += " Some of the look was left out, see the log.";
   }
#else
   (void)context;
#endif
}

#ifdef HAVE_ASSET_MODULE
std::string RetopologyPanel::layoutWarning(const AutoUnwrapResult& layout)
{
   const auto problems = autoUnwrapProblems(layout);
   std::string warning;
   for (const auto& problem : problems)
   {
      warning += (warning.empty() ? " Warning: the texture will show mirrored or smeared in places: " : "; ") + problem;
   }
   return warning.empty() ? warning : warning + ".";
}

void RetopologyPanel::autoUnwrap(EditorContext& context)
{
   const AutoUnwrapOptions options{.pack = {.resolution = _texture_size}};
   auto layout = autoUnwrapPart(context.document.scene(), context.library, _id, _result, options);
   if (!layout)
   {
      _status = "Auto Unwrap failed: " + layout.error();
      _layout.reset();
      return;
   }
   _layout = std::move(*layout);
   _layout_size = _texture_size;
   const auto image = drawUvLayout(*_layout, uv_layout_view_size);
   if (_layout_texture == 0)
   {
      glCreateTextures(GL_TEXTURE_2D, 1, &_layout_texture);
      glTextureStorage2D(_layout_texture, 1, GL_RGBA8, uv_layout_view_size, uv_layout_view_size);
      glTextureParameteri(_layout_texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
   }
   glTextureSubImage2D(_layout_texture, 0, 0, 0, image.size, image.size, GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
   char fill[64];
   std::snprintf(fill, sizeof(fill), "%.0f %%", 100.0 * _layout->fill);
   _status = "Auto Unwrap: " + std::to_string(_layout->charts.size()) + " charts, fill " + fill + ". Exports bake into this layout." +
             layoutWarning(*_layout);
}

void RetopologyPanel::drawLayout()
{
   if (!_layout || !ImGui::CollapsingHeader("UV layout", ImGuiTreeNodeFlags_DefaultOpen))
   {
      return;
   }
   const float image_side = std::min(ImGui::GetContentRegionAvail().x, 360.0f);
   ImGui::Image(static_cast<ImTextureID>(_layout_texture), ImVec2(image_side, image_side));
   ImGui::TextDisabled("Green true to size, red stretched, blue squeezed");
   for (const auto& chart : _layout->charts)
   {
      ImGui::Text(
         "%-22s stretch %.2f  worst %.2f%s",
         chart.name.c_str(),
         chart.stretch,
         chart.worst_stretch,
         chart.seam_turn != 0.0f ? "  seam moved" : ""
      );
   }
}
#endif

void RetopologyPanel::draw(EditorContext& context, VolumeSampler& sampler)
{
   auto& doc = context.document;
   const auto* part = doc.scene().find(doc.primary());
   context.wire = {};
   _new_result_unseen = false;
   const bool stale = _id != doc.primary() || _revision != doc.revision() || _generation != doc.generation();
   if (stale || !context.show_retopology)
   {
      _job.requestStop();
#ifdef HAVE_ASSET_MODULE
      _layout.reset();
#endif
      _result = {};
      _status.clear();
   }
   if (auto result = _job.takeResult())
   {
      if (!_job.stopRequested())
      {
         if (*result)
         {
            _result = std::move(**result);
            _new_result_unseen = true;
         }
         else
         {
            _status = result->error();
         }
      }
   }
   if (!context.show_retopology)
   {
      return;
   }
   ImGui::SetNextWindowSize({475, 605}, ImGuiCond_Appearing);
   if (ImGui::Begin("Retopology", &context.show_retopology))
   {
      if (!part || part->kind == SceneObject::Kind::Light || part->id == 0)
      {
         ImGui::TextWrapped("Select a shape or group in the scene.");
      }
      else
      {
         ImGui::Text("Primary selection  %s", part->name.c_str());
         ImGui::BeginDisabled(busy());
         int method = static_cast<int>(_method);
         bool changed = ImGui::Combo("Method", &method, "Fast / Sampled\0Shape Aware\0Adaptive\0Quad Remesh\0");
         _method = static_cast<RetopologyMethod>(method);
         const bool quad_remesh = _method == RetopologyMethod::QuadRemesh;
         if (_method != RetopologyMethod::Fast)
         {
            // 0 picks each round part's segments from its size, so it looks as round as the rest of the model.
            if (ImGui::SliderInt("Profile segments", &_segments, 0, 96, _segments ? "%d" : "By size", ImGuiSliderFlags_AlwaysClamp))
            {
               _segments = std::clamp(((_segments + 4) / 8) * 8, 0, 96);
               changed = true;
            }
         }
         if (_method == RetopologyMethod::Adaptive)
         {
            changed |= ImGui::DragFloat("Local error (mm)", &_deviation, 0.01f, 0.001f, 10.f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
         }
         changed |= ImGui::DragFloat("Cell size (mm)", &_step, 0.01f, 0.02f, 100.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
         const bool per_object = quad_remesh && _pieces;
         // With one mesh per object the budget is optional: without one, the tolerance sizes each object.
         changed |= ImGui::DragInt(
            "Triangle budget",
            &_budget,
            100,
            per_object ? 0 : 4,
            500000,
            _budget ? "%d" : (per_object ? "None: by tolerance" : "8000"),
            ImGuiSliderFlags_AlwaysClamp
         );
         if (per_object && ImGui::IsItemHovered())
         {
            ImGui::SetTooltip("Runtime triangles the whole export shares. 0: each object gets as many as its tolerance asks for.");
         }
         if (per_object && !_budget)
         {
            changed |= ImGui::SliderFloat("Tolerance", &_tolerance, 0.1f, 3.f, "%.1f %% of each object", ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::IsItemHovered())
            {
               ImGui::SetTooltip(
                  "How far each object's quads may stray from its surface, as a share of the object's size. Every object "
                  "gets as many quads as that takes: fewer on flat parts, more on round ones."
               );
            }
         }
         changed |= ImGui::SliderFloat("Crease angle", &_angle, 5, 120, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
         changed |= ImGui::SliderInt(quad_remesh ? "Smoothing passes" : "Relaxation passes", &_passes, 0, 8);
         if (quad_remesh)
         {
            int output = _pieces ? 0 : 1;
            changed |= ImGui::Combo("Output", &output, "One mesh per object\0One merged mesh\0");
            _pieces = output == 0;
            if (ImGui::IsItemHovered())
            {
               ImGui::SetTooltip(
                  "One mesh per object: every object of the group (case, lid, each button) gets its own mesh and quads, "
                  "named like the object; shapes blended into each other stay one mesh. Cuts still apply.\n"
                  "One merged mesh: one skin around everything, as for a print."
               );
            }
            if (_pieces)
            {
               changed |= ImGui::Checkbox("Combine objects that share a material", &_combine);
               if (ImGui::IsItemHovered())
               {
                  ImGui::SetTooltip("Joins objects that look the same into one mesh: fewer draw calls in a game.");
               }
               changed |= ImGui::Checkbox("Weld where they touch", &_weld);
               if (ImGui::IsItemHovered())
               {
                  ImGui::SetTooltip(
                     "Joins objects that overlap into one closed mesh: each keeps its own quads and a narrow strip "
                     "of quads runs along the seam. Joins that are not simple stay separate."
                  );
               }
            }
         }
         if (changed)
         {
#ifdef HAVE_ASSET_MODULE
            _layout.reset();  // the layout holds a copy of the old mesh; exporting it would write the old shape
#endif
            _result = {};
            _status.clear();
         }
         if (ImGui::Button("Generate") || std::exchange(_generate_requested, false))
         {
            start(context, sampler);
         }
         ImGui::EndDisabled();
         if (busy())
         {
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
            {
               _job.requestStop();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s", _job.stopRequested() ? "Cancelling..." : "Reducing mesh...");
         }
         if (_result.mesh && !_result.mesh->faces.empty())
         {
            ImGui::SameLine();
            if (ImGui::Button("Save OBJ + MTL..."))
            {
               save(context);
            }
#ifdef HAVE_ASSET_MODULE
            if (ImGui::Button("Export textured asset..."))
            {
               exportAsset(context);
            }
            if (ImGui::IsItemHovered())
            {
               ImGui::SetTooltip(
                  "Unwraps this mesh, bakes colour (with sculpt paint), normal, occlusion, roughness, metallic and curvature "
                  "maps from the model and saves a .glb (one file) or an .obj with PNG maps"
               );
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(110);
            const char* sizes[] = {"512 px", "1024 px", "2048 px", "4096 px"};
            int size_index = std::clamp(static_cast<int>(std::log2(static_cast<float>(_texture_size))) - 9, 0, 3);
            if (ImGui::Combo("Map size", &size_index, sizes, 4))
            {
               _texture_size = 512 << size_index;
            }
            if (ImGui::Button("Auto Unwrap"))
            {
               autoUnwrap(context);
            }
            if (ImGui::IsItemHovered())
            {
               ImGui::SetTooltip(
                  "Lays the texture out like a hand unwrap: one chart per part (Skeleton limbs, body, head, each shape), seams where "
                  "they are least seen, charts relaxed and packed with one texel density. The export then bakes into it."
               );
            }
            drawLayout();
#endif
            const auto tris = _result.mesh->faces.size() - _result.quads;
            const auto runtime = tris + 2 * _result.quads;
            if (_budget)
            {
               ImGui::Text("Quads %zu    Triangles %zu    Runtime %zu / %d", _result.quads, tris, runtime, _budget);
            }
            else
            {
               ImGui::Text("Quads %zu    Triangles %zu    Runtime %zu", _result.quads, tris, runtime);
            }
            if (!_result.pieces.empty())
            {
               ImGui::TextDisabled("%zu objects", _result.pieces.size());
            }
            else if (!_result.profiles.empty())
            {
               ImGui::TextDisabled("%zu profile parts / %zu sampled faces", _result.profiles.size(), _result.sampledFaces);
            }
            else if (_method == RetopologyMethod::ShapeAware)
            {
               ImGui::TextDisabled("No profile match. Used sampled mesh with planar cleanup.");
            }
            if (_result.fallback)
            {
               ImGui::TextDisabled("Used marching tetrahedra for this surface.");
            }
            else if (_result.source)
            {
               ImGui::TextDisabled("Sampled source triangles %zu", _result.source);
            }
            if (!_result.profiles.empty() && (_segments > 0) && (_result.segments < _segments))
            {
               ImGui::TextDisabled("Profile segments reduced to %d for budget.", _result.segments);
            }
            if (!_result.note.empty())
            {
               ImGui::TextWrapped("%s", _result.note.c_str());
            }
            if (_result.constrained)
            {
               ImGui::TextWrapped("Budget took priority over local error and crease preservation.");
            }
            ImGui::Checkbox("Overlay in viewport", &_overlay);
            ImGui::SliderFloat("Opacity", &_opacity, 0.f, 1.f, "%.2f");
            _dirty |= ImGui::Checkbox("Show diagonals", &_diagonals);
            ImGui::TextDisabled("Teal quads, amber triangles");
            if (ImGui::CollapsingHeader("Separate preview"))
            {
               _dirty |= ImGui::SliderFloat("Zoom", &_zoom, 0.6f, 6.f, "%.1fx");
               ImGui::TextWrapped("Drag to rotate, Shift-drag to pan, double-click to reset.");
               preview();
            }
         }
         if (!_status.empty())
         {
            ImGui::TextWrapped("%s", _status.c_str());
         }
      }
   }
   ImGui::End();
   if (context.show_retopology && _overlay && _result.mesh)
   {
      context.wire = {_result.mesh, 1.5f * _step, _opacity, _diagonals};
   }
}
