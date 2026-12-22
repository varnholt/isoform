#include "editor/retopologypanel.h"
#include <imgui.h>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <glm/glm.hpp>
#include <sstream>
#include "core/samplingregion.h"
#include "editor/filedialog.h"
#include "gpu/gl.h"

namespace
{
constexpr int side = 640;
constexpr double max_samples = 8000000;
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
   _stop.request_stop();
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

void RetopologyPanel::Result::combine(PolygonMesh sampled)
{
   sampledFaces = sampled.faces.size();
   sampledVertices = sampled.positions.size();
   for (const auto& part : profiles)
   {
      const auto offset = static_cast<uint32_t>(sampled.positions.size());
      const auto& local = part.second;
      sampled.positions.insert(sampled.positions.end(), local.positions.begin(), local.positions.end());
      for (auto face : local.faces)
      {
         for (auto& index : face.corners)
         {
            index += offset;
         }
         sampled.faces.push_back(face);
      }
   }
   quads = std::ranges::count_if(sampled.faces, [](const auto& f) { return f.quad(); });
   mesh = std::make_shared<PolygonMesh>(std::move(sampled));
}

void RetopologyPanel::start(EditorContext& context, VolumeSampler& sampler)
{
   auto& doc = context.document;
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
   const auto pairing = _method == 4 ? Pairing::NeuralQuadFlow : _method == 3 ? Pairing::QuadFlow : Pairing::Geometric;
   Result initial;
   const auto budget = static_cast<size_t>(_budget);
   size_t reserved = 0;
   std::optional<Scene> residual;
   if (_method != 0)
   {
      initial.segments = _segments;
      // Split only hard unions. Keep Boolean cutters and deformed groups
      // together so a procedural replacement cannot fill a cut.
      auto collect = [&](auto&& self, SceneObject& part) -> bool
      {
         if (part.kind == SceneObject::Kind::Light)
         {
            return false;
         }
         const bool group = part.kind == SceneObject::Kind::Group;
         if (group && part.modifiers.empty() &&
             std::ranges::all_of(
                part.children,
                [](const auto& child)
                { return !child.visible || child.kind == SceneObject::Kind::Light || child.operation.type_id == "union"; }
             ))
         {
            bool sampled = false;
            for (auto& child : part.children)
            {
               if (child.visible)
               {
                  child.visible = self(self, child);
                  sampled |= child.visible;
               }
            }
            return sampled;
         }
         if (!group && part.kind != SceneObject::Kind::Shape)
         {
            return true;
         }
         auto mesh = profileMesh(part, initial.segments);
         if (!mesh)
         {
            return true;
         }
         const auto world = doc.scene().worldMatrix(part.id);
         const float det = glm::determinant(glm::mat3(world));
         if (det == 0)
         {
            return true;
         }
         for (auto& position : mesh->positions)
         {
            position = V(world * glm::vec4(position, 1));
         }
         if (det < 0)
         {
            for (auto& face : mesh->faces)
            {
               std::swap(face.corners[1], face.corners[3]);
            }
         }
         initial.profiles.emplace_back(group ? part.children.front().id : part.id, std::move(*mesh));
         return false;
      };
      bool sampled = true;
      for (;;)
      {
         residual.emplace(doc.scene());
         initial.profiles.clear();
         bool transformed = false;
         for (auto* parent = residual->parentOf(_id); parent; parent = residual->parentOf(parent->id))
         {
            transformed |= !parent->modifiers.empty();
         }
         sampled = transformed || collect(collect, *residual->find(_id));
         reserved = 0;
         for (const auto& part : initial.profiles)
         {
            reserved += part.second.faces.size() + std::ranges::count_if(part.second.faces, [](const auto& face) { return face.quad(); });
         }
         // Leave room for the sampled surface when reducing an assembly.
         if (initial.segments <= 8 || reserved <= (sampled ? budget * 2 / 5 : budget))
         {
            break;
         }
         initial.segments -= 8;
      }
      // At very low budgets the fixed bevels and caps alone can exceed
      // the limit. Keep the parts separate and reduce their triangulations.
      const size_t allowance = sampled ? budget * 3 / 5 : budget;
      if (reserved > allowance)
      {
         initial.constrained = true;
         const size_t original = reserved;
         reserved = 0;
         for (auto& part : initial.profiles)
         {
            auto mesh = part.second.triangulate();
            const auto quota = std::max<size_t>(4, mesh.triangleCount() * allowance / original);
            const auto fit = reduceToBudget(mesh, quota, _angle);
            if (!fit)
            {
               _status = fit.error();
               return;
            }
            auto paired = pairTriangles(mesh, pairing, _angle);
            if (!paired)
            {
               _status = paired.error();
               return;
            }
            reserved += *fit;
            part.second = std::move(*paired);
         }
      }
      if (reserved + (sampled ? 4 : 0) > budget)
      {
         _status = "Budget too small to keep all parts closed. Increase the triangle budget.";
         return;
      }
      if (initial.profiles.empty())
      {
         residual.reset();
      }
      if (!sampled && !initial.profiles.empty())
      {
         initial.combine({});
         _result = std::move(initial);
         return;
      }
   }
   auto code = generateObjectCode(residual ? *residual : doc.scene(), context.library, _id);
   if (!code.errors.empty())
   {
      _status = code.errors.front();
      return;
   }
   auto bounds = context.scene_bounds ? context.scene_bounds->boundsOf(_id) : std::nullopt;
   if (!bounds)
   {
      bounds = sampler.findBounds(code, surfaceSearchBox(doc.scene()), _status);
   }
   if (!bounds)
   {
      if (_status.empty())
      {
         _status = "No surface found.";
      }
      return;
   }
   auto grid = gridAround(*bounds, _step);
   if (sampleCount(grid) > max_samples)
   {
      _status = "Grid exceeds 8 million samples. Increase cell size.";
      return;
   }
   Mesh source;
   if (!sampler.mesh(code, grid, source, _status))
   {
      return;
   }
   if (source.indices.empty())
   {
      _status = "No surface sampled. Try a smaller cell size.";
      return;
   }
   _stop = std::stop_source{};
   const RemeshSettings settings{budget - reserved, _angle, _passes, _method >= 2 ? _deviation : 0.f, _method >= 3};
   _job = std::async(
      std::launch::async,
      [budget,
       pairing,
       cleanup = _method == 1,
       result = std::move(initial),
       grid = std::move(grid),
       source = std::move(source),
       settings,
       token = _stop.get_token()]() mutable -> Outcome
      {
         result.source = source.triangleCount();
         auto reduced = remesh(grid, settings, std::move(source), token);
         if (!reduced && !token.stop_requested())
         {
            // Coincident sharp feature vertices can make the dual mesh unsuitable for reduction.
            result.fallback = true;
            result.source = 0;
            reduced = remesh(grid, settings, {}, token);
         }
         if (!reduced)
         {
            return std::unexpected(reduced.error());
         }
         if (token.stop_requested())
         {
            return std::unexpected("Cancelled");
         }
         if (cleanup)
         {
            // Profile groups can still contain sampled parts. Dissolve their
            // planar interiors after the legacy reduction and relaxation.
            const auto count = reduced->mesh.triangleCount();
            auto flat = remesh(grid, {count, settings.feature_angle, 0, grid.cell_size * 0.0001f, true}, std::move(reduced->mesh), token);
            if (!flat)
            {
               return std::unexpected(flat.error());
            }
            reduced = std::move(flat);
         }
         if (reduced->mesh.triangleCount() > settings.target_triangles)
         {
            result.constrained = true;
            auto fit = reduceToBudget(reduced->mesh, settings.target_triangles, settings.feature_angle, token);
            if (!fit)
            {
               return std::unexpected(fit.error());
            }
         }
         auto mixed = pairTriangles(reduced->mesh, pairing, settings.feature_angle);
         if (!mixed)
         {
            return std::unexpected(mixed.error());
         }
         result.combine(std::move(*mixed));
         if (result.mesh->faces.size() + result.quads > budget)
         {
            return std::unexpected("Combined mesh exceeds triangle budget.");
         }
         return result;
      }
   );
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
   std::ostringstream data;
   data << "mtllib " << mtl.filename().string() << "\n";
   ObjWriter writer;
   std::vector<int> ids;
   auto append = [&](int id, PolygonMesh copy)
   {
      ids.push_back(id);
      return writer.append(data, copy, glm::mat4(1), id, context.document.scene().find(id)->name, true);
   };
   if (_result.sampledFaces)
   {
      auto sampled = *_result.mesh;
      sampled.positions.resize(_result.sampledVertices);
      sampled.faces.resize(_result.sampledFaces);
      if (!append(_id, std::move(sampled)))
      {
         _status = "Could not encode the sampled mesh.";
         return;
      }
   }
   for (const auto& part : _result.profiles)
   {
      if (!append(part.first, part.second))
      {
         _status = "Could not encode profile geometry.";
         return;
      }
   }
   std::ofstream material(mtl);
   writePartMaterials(material, context.document.scene(), context.library, ids);
   material.close();
   if (!material)
   {
      _status = "Could not save MTL.";
      return;
   }
   std::ofstream file(*path);
   file << data.str();
   file.close();
   _status = file ? "Saved OBJ and MTL." : "Could not save OBJ.";
}

void RetopologyPanel::draw(EditorContext& context, VolumeSampler& sampler)
{
   auto& doc = context.document;
   const auto* part = doc.scene().find(doc.primary());
   context.wire = {};
   const bool stale = _id != doc.primary() || _revision != doc.revision() || _generation != doc.generation();
   if (stale || !context.show_retopology)
   {
      _stop.request_stop();
      _result = {};
      _status.clear();
   }
   if (busy() && _job.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
   {
      auto result = _job.get();
      if (!_stop.stop_requested())
      {
         if (result)
         {
            _result = std::move(*result);
         }
         else
         {
            _status = result.error();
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
         bool changed =
            ImGui::Combo("Method", &_method, "Fast / Sampled\0Shape Aware\0Adaptive\0Quad Flow\0Neural Quad Flow (experimental)\0");
         if (_method == 4)
         {
            ImGui::TextWrapped("A local model ranks triangle pairs on sampled surfaces. Profiles keep their original loops.");
         }
         if (_method != 0)
         {
            if (ImGui::SliderInt("Profile segments", &_segments, 8, 96, "%d", ImGuiSliderFlags_AlwaysClamp))
            {
               _segments = std::clamp(((_segments + 4) / 8) * 8, 8, 96);
               changed = true;
            }
         }
         if (_method >= 2)
         {
            changed |= ImGui::DragFloat("Local error (mm)", &_deviation, 0.01f, 0.001f, 10.f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
         }
         changed |= ImGui::DragFloat("Cell size (mm)", &_step, 0.01f, 0.02f, 100.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
         changed |= ImGui::DragInt("Triangle budget", &_budget, 100, 4, 500000, "%d", ImGuiSliderFlags_AlwaysClamp);
         changed |= ImGui::SliderFloat("Crease angle", &_angle, 5, 120, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
         changed |= ImGui::SliderInt("Relaxation passes", &_passes, 0, 8);
         if (changed)
         {
            _result = {};
            _status.clear();
         }
         if (ImGui::Button("Generate"))
         {
            start(context, sampler);
         }
         ImGui::EndDisabled();
         if (busy())
         {
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
            {
               _stop.request_stop();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%s", _stop.stop_requested() ? "Cancelling..." : "Reducing mesh...");
         }
         if (_result.mesh && !_result.mesh->faces.empty())
         {
#ifdef _WIN32
            ImGui::SameLine();
            if (ImGui::Button("Save OBJ + MTL..."))
            {
               save(context);
            }
#endif
            const auto tris = _result.mesh->faces.size() - _result.quads;
            const auto runtime = tris + 2 * _result.quads;
            ImGui::Text("Quads %zu    Triangles %zu    Runtime %zu / %d", _result.quads, tris, runtime, _budget);
            if (!_result.profiles.empty())
            {
               ImGui::TextDisabled("%zu profile parts / %zu sampled faces", _result.profiles.size(), _result.sampledFaces);
            }
            else if (_method == 1)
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
            if (!_result.profiles.empty() && _result.segments < _segments)
            {
               ImGui::TextDisabled("Profile segments reduced to %d for budget.", _result.segments);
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
