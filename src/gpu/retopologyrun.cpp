#include "gpu/retopologyrun.h"
#include <algorithm>
#include <glm/glm.hpp>
#include "core/quadremesh.h"
#include "core/revolvemesh.h"
#include "core/samplingregion.h"
#include "core/shadergenerator.h"
#include "gpu/volumesampler.h"

namespace
{
constexpr double max_samples = 8000000;

size_t runtimeTriangles(const PolygonMesh& mesh)
{
   return mesh.faces.size() + std::ranges::count_if(mesh.faces, [](const auto& face) { return face.quad(); });
}
}  // namespace

std::vector<std::pair<int, PolygonMesh>> RetopologyResult::parts(int id) const
{
   std::vector<std::pair<int, PolygonMesh>> result;
   if (sampledFaces > 0)
   {
      auto sampled = *mesh;
      sampled.positions.resize(sampledVertices);
      sampled.faces.resize(sampledFaces);
      result.emplace_back(id, std::move(sampled));
   }
   result.insert(result.end(), profiles.begin(), profiles.end());
   return result;
}

void RetopologyResult::combine(PolygonMesh sampled)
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

std::expected<std::variant<RetopologyJob, RetopologyResult>, std::string> prepareRetopology(
   const Scene& scene,
   const NodeLibrary& library,
   int id,
   const RetopologyOptions& options,
   VolumeSampler& sampler,
   std::optional<Bounds> bounds
)
{
   const auto pairing = options.method >= 3 ? Pairing::QuadFlow : Pairing::Geometric;
   RetopologyResult initial;
   const auto budget = options.budget;
   size_t reserved = 0;
   std::optional<Scene> residual;
   if (options.method != 0)
   {
      initial.segments = options.segments;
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
         const auto world = scene.worldMatrix(part.id);
         const float det = glm::determinant(glm::mat3(world));
         if (det == 0)
         {
            return true;
         }
         for (auto& position : mesh->positions)
         {
            position = glm::vec3(world * glm::vec4(position, 1));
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
         residual.emplace(scene);
         initial.profiles.clear();
         bool transformed = false;
         for (auto* parent = residual->parentOf(id); parent; parent = residual->parentOf(parent->id))
         {
            transformed |= !parent->modifiers.empty();
         }
         sampled = transformed || collect(collect, *residual->find(id));
         reserved = 0;
         for (const auto& part : initial.profiles)
         {
            reserved += runtimeTriangles(part.second);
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
            const auto fit = reduceToBudget(mesh, quota, options.crease);
            if (!fit)
            {
               return std::unexpected(fit.error());
            }
            auto paired = pairTriangles(mesh, pairing, options.crease);
            if (!paired)
            {
               return std::unexpected(paired.error());
            }
            reserved += *fit;
            part.second = std::move(*paired);
         }
      }
      if (reserved + (sampled ? 4 : 0) > budget)
      {
         return std::unexpected("Budget too small to keep all parts closed. Increase the triangle budget.");
      }
      if (initial.profiles.empty())
      {
         residual.reset();
      }
      if (!sampled && !initial.profiles.empty())
      {
         initial.combine({});
         return initial;
      }
   }
   auto code = generateObjectCode(residual ? *residual : scene, library, id);
   if (!code.errors.empty())
   {
      return std::unexpected(code.errors.front());
   }
   std::string error;
   if (!bounds)
   {
      bounds = sampler.findBounds(code, surfaceSearchBox(scene), error);
   }
   if (!bounds)
   {
      return std::unexpected(error.empty() ? "No surface found." : error);
   }
   auto grid = gridAround(*bounds, options.cell_size);
   if (sampleCount(grid) > max_samples)
   {
      return std::unexpected("Grid exceeds 8 million samples. Increase cell size.");
   }
   Mesh source;
   if (!sampler.mesh(code, grid, source, error))
   {
      return std::unexpected(error);
   }
   if (source.indices.empty())
   {
      return std::unexpected("No surface sampled. Try a smaller cell size.");
   }
   const auto method = options.method;
   const RemeshSettings settings{budget - reserved, options.crease, options.passes, method >= 2 ? options.deviation : 0.f, method >= 3};
   return RetopologyJob{std::move(initial), std::move(grid), std::move(source), settings, pairing, method == 1, budget, method == 4};
}

std::expected<RetopologyResult, std::string> runRetopology(RetopologyJob job, StopToken stop)
{
   auto& result = job.result;
   const auto& settings = job.settings;
   const auto& grid = job.grid;
   result.source = job.source.triangleCount();
   if (job.quad_remesh)
   {
      auto quads = quadRemesh(job.source, grid, {settings.target_triangles, settings.feature_angle, settings.relaxation_passes}, stop);
      if (stop.stopRequested())
      {
         return std::unexpected("Cancelled");
      }
      if (quads)
      {
         result.combine(std::move(*quads));
         return std::move(result);
      }
      // Keep the panel usable: reduce the surface the older way and say why.
      result.note = quads.error() + " Reduced the sampled surface instead.";
   }
   auto reduced = remesh(grid, settings, std::move(job.source), stop);
   if (!reduced && !stop.stopRequested())
   {
      // Coincident sharp feature vertices can make the dual mesh unsuitable for reduction.
      result.fallback = true;
      result.source = 0;
      reduced = remesh(grid, settings, {}, stop);
   }
   if (!reduced)
   {
      return std::unexpected(reduced.error());
   }
   if (stop.stopRequested())
   {
      return std::unexpected("Cancelled");
   }
   if (job.cleanup)
   {
      // Profile groups can still contain sampled parts. Dissolve their
      // planar interiors after the legacy reduction and relaxation.
      const auto count = reduced->mesh.triangleCount();
      auto flat = remesh(grid, {count, settings.feature_angle, 0, grid.cell_size * 0.0001f, true}, std::move(reduced->mesh), stop);
      if (!flat)
      {
         return std::unexpected(flat.error());
      }
      reduced = std::move(flat);
   }
   if (reduced->mesh.triangleCount() > settings.target_triangles)
   {
      result.constrained = true;
      auto fit = reduceToBudget(reduced->mesh, settings.target_triangles, settings.feature_angle, stop);
      if (!fit)
      {
         return std::unexpected(fit.error());
      }
   }
   auto mixed = pairTriangles(reduced->mesh, job.pairing, settings.feature_angle);
   if (!mixed)
   {
      return std::unexpected(mixed.error());
   }
   result.combine(std::move(*mixed));
   if (result.mesh->faces.size() + result.quads > job.budget)
   {
      return std::unexpected("Combined mesh exceeds triangle budget.");
   }
   return std::move(result);
}
