#include "gpu/checks/sculptchecks.h"

#include <cmath>
#include <cstdio>
#include <glm/geometric.hpp>
#include <string>

#include "core/marchingtetrahedra.h"
#include "core/samplingregion.h"
#include "core/shadergenerator.h"
#include "gpu/sculptbake.h"
#include "gpu/volumesampler.h"

namespace gpucheck
{
namespace
{
constexpr float sphere_radius_mm = 12.0f;
constexpr glm::vec3 sphere_position{30.0f, -10.0f, 15.0f};
constexpr float cell_mm = 0.5f;
constexpr int directions = 200;  // points spread over the sphere by the golden angle
}  // namespace

bool checkSculptConversion(const CheckContext& context)
{
   const NodeLibrary& library = context.library;
   Scene scene;
   SceneObject sphere = scene.makeShape(requireType(library, "sphere"), requireType(library, "union"));
   setValue(sphere.shape, requireType(library, "sphere"), "radius", glm::vec3(sphere_radius_mm));
   sphere.transform.position = sphere_position;
   const int id = scene.insert(sphere, 0, 0);

   VolumeSampler sampler;
   std::string error;
   if (!sampler.initialize(error) || !convertToSculpt(sampler, scene, library, id, cell_mm, error))
   {
      std::printf("sculpt: conversion failed: %s\n", error.c_str());
      return false;
   }
   const SceneObject* converted = scene.find(id);
   if ((converted == nullptr) || (converted->kind != SceneObject::Kind::Volume) || !converted->volume ||
       (converted->transform.position != sphere_position))
   {
      std::printf("sculpt: the converted object lost its kind, volume or place\n");
      return false;
   }
   const VoxelVolume& volume = *converted->volume;

   // the volume is in the object's own space: the sphere's surface lies at radius around its origin
   float worst = 0.0f;
   for (int i = 0; i < directions; ++i)
   {
      const float z = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / directions;
      const float ring = std::sqrt(1.0f - z * z);
      const float angle = 2.39996323f * static_cast<float>(i);
      const glm::vec3 direction{ring * std::cos(angle), ring * std::sin(angle), z};
      worst = std::max(worst, std::abs(volume.sample(direction * sphere_radius_mm)));
   }
   std::printf("sculpt: %d x %d x %d samples, surface off by at most %.3f mm\n", volume.size.x, volume.size.y, volume.size.z, worst);
   if (worst > volume.cell_size)
   {
      std::printf("sculpt: the volume does not hold the sphere's surface\n");
      return false;
   }

   // the scene code reads the volume from its texture: a sampled grid shows the sphere where it was
   const GeneratedScene code = generateSceneCode(scene, library, ParameterBinding::Live);
   if (!code.errors.empty() || (code.volume_object_ids.size() != 1))
   {
      std::printf("sculpt: scene code: %s\n", code.errors.empty() ? "no volume" : code.errors.front().c_str());
      return false;
   }
   DistanceGrid grid;
   grid.cell_size = 1.0f;
   grid.origin = sphere_position - glm::vec3(sphere_radius_mm + 4.0f);
   grid.size = glm::ivec3(static_cast<int>(2.0f * (sphere_radius_mm + 4.0f)) + 1);
   if (!sampler.sample(code, grid, error))
   {
      std::printf("sculpt: sampling the scene failed: %s\n", error.c_str());
      return false;
   }
   float worst_sample = 0.0f;
   for (int z = 0; z < grid.size.z; ++z)
   {
      for (int y = 0; y < grid.size.y; ++y)
      {
         for (int x = 0; x < grid.size.x; ++x)
         {
            const glm::vec3 point = grid.origin + glm::vec3(x, y, z) * grid.cell_size;
            const float exact = glm::length(point - sphere_position) - sphere_radius_mm;
            if (std::abs(exact) < 2.0f)
            {
               worst_sample = std::max(worst_sample, std::abs(grid.at(x, y, z) - exact));
            }
         }
      }
   }
   if (worst_sample > volume.cell_size)
   {
      std::printf("sculpt: the shader reads the volume wrongly (off by %.3f mm near the surface)\n", worst_sample);
      return false;
   }

   // meshing the scene, as STL export does, finds the sphere
   const auto bounds = sampler.findBounds(code, surfaceSearchBox(scene), error);
   if (!bounds)
   {
      std::printf("sculpt: no bounds for the converted scene %s\n", error.c_str());
      return false;
   }
   DistanceGrid mesh_grid = gridAround(*bounds, cell_mm);
   Mesh mesh;
   if (!sampler.mesh(code, mesh_grid, mesh, error) || mesh.triangleCount() == 0)
   {
      std::printf("sculpt: meshing failed %s\n", error.c_str());
      return false;
   }
   float worst_vertex = 0.0f;
   for (const auto& vertex : mesh.positions)
   {
      worst_vertex = std::max(worst_vertex, std::abs(glm::length(vertex - sphere_position) - sphere_radius_mm));
   }
   std::printf("sculpt: mesh of %zu triangles, vertices off the sphere by at most %.3f mm\n", mesh.triangleCount(), worst_vertex);
   return worst_vertex <= volume.cell_size;
}
}  // namespace gpucheck
