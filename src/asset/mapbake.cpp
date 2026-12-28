#include "asset/mapbake.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/geometric.hpp>

#include "gpu/surfacesampler.h"

namespace
{
// passes of edge padding: each grows the charts by one texel
constexpr int dilation_passes = 16;
// how many texels are sampled at once: enough to keep the GPU busy, few enough to stay small at 16384 px
constexpr std::size_t bake_chunk = std::size_t{1} << 20;

std::uint8_t toByte(float value)
{
   return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

float linearToSrgb(float value)
{
   value = std::clamp(value, 0.0f, 1.0f);
   return (value <= 0.0031308f) ? 12.92f * value : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
}

/// grows covered texels into empty neighbours; covered marks which texels hold a value
void dilate(std::vector<BakedImage*> images, std::vector<std::uint8_t> covered, int size)
{
   std::vector<std::array<int, 4>> sum(images.size());
   for (int pass = 0; pass < dilation_passes; ++pass)
   {
      auto next = covered;
      for (int y = 0; y < size; ++y)
      {
         for (int x = 0; x < size; ++x)
         {
            const auto texel = y * size + x;
            if (covered[texel])
            {
               continue;
            }
            std::ranges::fill(sum, std::array<int, 4>{});
            int count = 0;
            for (int dy = -1; dy <= 1; ++dy)
            {
               for (int dx = -1; dx <= 1; ++dx)
               {
                  const auto nx = x + dx;
                  const auto ny = y + dy;
                  if ((nx < 0) || (ny < 0) || (nx >= size) || (ny >= size) || !covered[ny * size + nx])
                  {
                     continue;
                  }
                  for (std::size_t i = 0; i < images.size(); ++i)
                  {
                     for (int c = 0; c < 4; ++c)
                     {
                        sum[i][c] += images[i]->rgba[4 * (ny * size + nx) + c];
                     }
                  }
                  ++count;
               }
            }
            if (count == 0)
            {
               continue;
            }
            for (std::size_t i = 0; i < images.size(); ++i)
            {
               for (int c = 0; c < 4; ++c)
               {
                  images[i]->rgba[4 * texel + c] = static_cast<std::uint8_t>(sum[i][c] / count);
               }
            }
            next[texel] = 1;
         }
      }
      covered = std::move(next);
   }
}
}  // namespace

std::vector<glm::vec3> vertexNormals(const UvMesh& mesh)
{
   std::uint32_t sources = 0;
   for (const auto source : mesh.source_index)
   {
      sources = std::max(sources, source + 1);
   }
   std::vector<glm::vec3> by_source(sources, glm::vec3(0.0f));
   for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
   {
      const auto a = mesh.indices[t];
      const auto b = mesh.indices[t + 1];
      const auto c = mesh.indices[t + 2];
      // area weighted
      const auto face = glm::cross(mesh.positions[b] - mesh.positions[a], mesh.positions[c] - mesh.positions[a]);
      by_source[mesh.source_index[a]] += face;
      by_source[mesh.source_index[b]] += face;
      by_source[mesh.source_index[c]] += face;
   }
   std::vector<glm::vec3> normals(mesh.positions.size());
   for (std::size_t v = 0; v < normals.size(); ++v)
   {
      const auto n = by_source[mesh.source_index[v]];
      const auto length = glm::length(n);
      normals[v] = (length > 0.0f) ? n / length : glm::vec3(0.0f, 0.0f, 1.0f);
   }
   return normals;
}

std::vector<glm::vec4> vertexTangents(const UvMesh& mesh, const std::vector<glm::vec3>& normals)
{
   std::vector<glm::vec3> tangents(mesh.positions.size(), glm::vec3(0.0f));
   std::vector<glm::vec3> bitangents(mesh.positions.size(), glm::vec3(0.0f));
   for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
   {
      const std::uint32_t v[3] = {mesh.indices[t], mesh.indices[t + 1], mesh.indices[t + 2]};
      const auto e1 = mesh.positions[v[1]] - mesh.positions[v[0]];
      const auto e2 = mesh.positions[v[2]] - mesh.positions[v[0]];
      const auto d1 = mesh.uvs[v[1]] - mesh.uvs[v[0]];
      const auto d2 = mesh.uvs[v[2]] - mesh.uvs[v[0]];
      const auto det = d1.x * d2.y - d2.x * d1.y;
      if (std::abs(det) < 1e-12f)
      {
         continue;
      }
      const auto tangent = (e1 * d2.y - e2 * d1.y) / det;
      const auto bitangent = (e2 * d1.x - e1 * d2.x) / det;
      for (const auto i : v)
      {
         tangents[i] += tangent;
         bitangents[i] += bitangent;
      }
   }
   std::vector<glm::vec4> result(mesh.positions.size());
   for (std::size_t i = 0; i < result.size(); ++i)
   {
      const auto& n = normals[i];
      auto t = tangents[i] - n * glm::dot(n, tangents[i]);
      if (glm::length(t) < 1e-12f)
      {
         t = glm::cross((std::abs(n.z) < 0.9f) ? glm::vec3(0, 0, 1) : glm::vec3(1, 0, 0), n);
      }
      t = glm::normalize(t);
      const auto handedness = (glm::dot(glm::cross(n, t), bitangents[i]) < 0.0f) ? -1.0f : 1.0f;
      result[i] = glm::vec4(t, handedness);
   }
   return result;
}

bool bakeMaps(
   SurfaceSampler& sampler,
   const GeneratedScene& scene,
   const UvMesh& mesh,
   int size,
   float occlusion_distance,
   BakedMaps& maps,
   std::string& error
)
{
   const auto normals = vertexNormals(mesh);
   const auto tangents = vertexTangents(mesh, normals);

   for (auto* image : {&maps.color, &maps.normal, &maps.occlusion, &maps.curvature})
   {
      image->size = size;
      image->rgba.assign(static_cast<std::size_t>(size) * size * 4, 0);
   }
   maps.texels = 0;

   // texel centres inside each triangle, with the interpolated position and tangent frame; they are sampled and
   // written in chunks, so a large texture never holds every texel's point and sample at once
   std::vector<int> texel_of_point;
   std::vector<glm::vec3> points;
   std::vector<glm::vec3> point_normals;
   std::vector<glm::vec4> point_tangents;
   std::vector<std::uint8_t> covered(static_cast<std::size_t>(size) * size, 0);
   std::vector<SurfaceSample> samples;
   // curvature compares samples a little apart, so the sampling grid of the field does not show as noise; one
   // occlusion distance is the radius that reads as fully convex (white) or fully concave (black)
   const auto curvature_step = 0.1f * occlusion_distance;
   const auto flush = [&]()
   {
      if (!sampler.sample(scene, points, point_normals, occlusion_distance, curvature_step, samples, error))
      {
         return false;
      }
      for (std::size_t i = 0; i < samples.size(); ++i)
      {
         const auto& s = samples[i];
         const auto texel = static_cast<std::size_t>(texel_of_point[i]) * 4;
         const glm::vec3 c(linearToSrgb(s.color.r), linearToSrgb(s.color.g), linearToSrgb(s.color.b));
         maps.color.rgba[texel] = toByte(c.r);
         maps.color.rgba[texel + 1] = toByte(c.g);
         maps.color.rgba[texel + 2] = toByte(c.b);
         maps.color.rgba[texel + 3] = 255;

         // the field's normal in the tangent frame of the mesh
         const auto& n = point_normals[i];
         auto t = glm::vec3(point_tangents[i]);
         t = glm::normalize(t - n * glm::dot(n, t));
         const auto b = glm::cross(n, t) * ((point_tangents[i].w < 0.0f) ? -1.0f : 1.0f);
         const glm::vec3 local(glm::dot(s.normal, t), glm::dot(s.normal, b), std::max(glm::dot(s.normal, n), 0.05f));
         const auto unit = glm::normalize(local);
         maps.normal.rgba[texel] = toByte(unit.x * 0.5f + 0.5f);
         maps.normal.rgba[texel + 1] = toByte(unit.y * 0.5f + 0.5f);
         maps.normal.rgba[texel + 2] = toByte(unit.z * 0.5f + 0.5f);
         maps.normal.rgba[texel + 3] = 255;

         maps.occlusion.rgba[texel] = toByte(s.occlusion);
         maps.occlusion.rgba[texel + 1] = toByte(s.roughness);
         maps.occlusion.rgba[texel + 2] = toByte(s.metallic);
         maps.occlusion.rgba[texel + 3] = 255;

         // the Laplacian of a sphere of radius r is 2 / r: flat surfaces are mid grey
         const auto curvature = 0.5f + 0.5f * std::clamp(0.5f * s.curvature * occlusion_distance, -1.0f, 1.0f);
         for (int channel = 0; channel < 3; ++channel)
         {
            maps.curvature.rgba[texel + channel] = toByte(curvature);
         }
         maps.curvature.rgba[texel + 3] = 255;
      }
      maps.texels += samples.size();
      texel_of_point.clear();
      points.clear();
      point_normals.clear();
      point_tangents.clear();
      return true;
   };
   for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
   {
      const std::uint32_t v[3] = {mesh.indices[t], mesh.indices[t + 1], mesh.indices[t + 2]};
      glm::vec2 p[3];
      for (int i = 0; i < 3; ++i)
      {
         p[i] = mesh.uvs[v[i]] * static_cast<float>(size);
      }
      const auto area = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (p[1].y - p[0].y);
      if (std::abs(area) < 1e-9f)
      {
         continue;
      }
      const auto min_x = std::max(0, static_cast<int>(std::floor(std::min({p[0].x, p[1].x, p[2].x}))));
      const auto max_x = std::min(size - 1, static_cast<int>(std::ceil(std::max({p[0].x, p[1].x, p[2].x}))));
      const auto min_y = std::max(0, static_cast<int>(std::floor(std::min({p[0].y, p[1].y, p[2].y}))));
      const auto max_y = std::min(size - 1, static_cast<int>(std::ceil(std::max({p[0].y, p[1].y, p[2].y}))));
      for (int y = min_y; y <= max_y; ++y)
      {
         for (int x = min_x; x <= max_x; ++x)
         {
            const glm::vec2 c(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
            const auto w0 = ((p[1].x - c.x) * (p[2].y - c.y) - (p[2].x - c.x) * (p[1].y - c.y)) / area;
            const auto w1 = ((p[2].x - c.x) * (p[0].y - c.y) - (p[0].x - c.x) * (p[2].y - c.y)) / area;
            const auto w2 = 1.0f - w0 - w1;
            if ((w0 < 0.0f) || (w1 < 0.0f) || (w2 < 0.0f))
            {
               continue;
            }
            // image row 0 is v = 1
            const auto texel = (size - 1 - y) * size + x;
            if (covered[texel])
            {
               continue;
            }
            covered[texel] = 1;
            texel_of_point.push_back(texel);
            points.push_back(mesh.positions[v[0]] * w0 + mesh.positions[v[1]] * w1 + mesh.positions[v[2]] * w2);
            point_normals.push_back(glm::normalize(normals[v[0]] * w0 + normals[v[1]] * w1 + normals[v[2]] * w2));
            point_tangents.push_back(tangents[v[0]] * w0 + tangents[v[1]] * w1 + tangents[v[2]] * w2);
            if ((points.size() >= bake_chunk) && !flush())
            {
               return false;
            }
         }
      }
   }

   if (!points.empty() && !flush())
   {
      return false;
   }
   dilate({&maps.color, &maps.normal, &maps.occlusion, &maps.curvature}, covered, size);
   return true;
}
