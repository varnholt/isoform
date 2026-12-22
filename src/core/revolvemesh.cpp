#include "core/revolvemesh.h"
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <iomanip>
#include <numbers>
#include <set>
#include <span>
#include <sstream>
#include "core/extrudemesh.h"
#include "core/outlinecurve.h"

namespace
{
using Point = glm::vec2;
using Ring = std::vector<uint32_t>;
constexpr float tau = 2 * std::numbers::pi_v<float>;

struct Builder
{
   int segments;
   PolygonMesh mesh;

   Ring ring(Point p)
   {
      Ring ids;
      for (int i = 0; i < segments; ++i)
      {
         float a = tau * i / segments - std::numbers::pi_v<float> * 0.75f;
         ids.push_back(static_cast<uint32_t>(mesh.positions.size()));
         mesh.positions.emplace_back(p.x * std::cos(a), p.x * std::sin(a), p.y);
      }
      return ids;
   }

   void bridge(const Ring& a, const Ring& b)
   {
      for (int i = 0; i < segments; i++)
      {
         int j = (i + 1) % segments;
         mesh.faces.push_back({{a[i], a[j], b[j], b[i]}});
      }
   }

   // Map concentric squares to circles. Boundary indices reuse the exact
   // positions of the outer ring so the cap needs no welding or pole fan.
   void cap(const Ring& rim, Point edge, float centre, bool bottom)
   {
      const int n = segments / 4;
      std::vector<uint32_t> grid((n + 1) * (n + 1));
      auto at = [&](int i, int j) -> uint32_t& { return grid[j * (n + 1) + i]; };
      for (int j = 0; j <= n; j++)
      {
         for (int i = 0; i <= n; i++)
         {
            if (!j)
            {
               at(i, j) = rim[i];
            }
            else if (i == n)
            {
               at(i, j) = rim[n + j];
            }
            else if (j == n)
            {
               at(i, j) = rim[3 * n - i];
            }
            else if (!i)
            {
               at(i, j) = rim[4 * n - j];
            }
            else
            {
               float u = 2.f * i / n - 1, v = 2.f * j / n - 1;
               float t = std::max(std::abs(u), std::abs(v));
               float a = 0;
               if (t > 0)
               {
                  if (std::abs(u) >= std::abs(v))
                  {
                     a = tau * (v / u / 8 + (u < 0 ? 0.5f : 0.f));
                  }
                  else
                  {
                     a = tau * ((v < 0 ? -0.25f : 0.25f) - u / v / 8);
                  }
               }
               at(i, j) = static_cast<uint32_t>(mesh.positions.size());
               mesh.positions.emplace_back(edge.x * t * std::cos(a), edge.x * t * std::sin(a), std::lerp(centre, edge.y, t));
            }
            if (i && j)
            {
               PolygonFace face{{at(i - 1, j - 1), at(i, j - 1), at(i, j), at(i - 1, j)}};
               if (bottom)
               {
                  std::swap(face.corners[1], face.corners[3]);
               }
               mesh.faces.push_back(face);
            }
         }
      }
   }
};

// Clip the closed profile against radius zero. A solid needs a single
// continuous outer chain. Multiple crossings can represent separate shells.
std::expected<std::vector<Point>, std::string> profile(const SceneObject& o)
{
   const auto& shape = o.shape;
   if (shape.type_id == "cylinder" && o.modifiers.empty() && shape.values.size() >= 2)
   {
      float r = shape.values[0].x, h = shape.values[1].x;
      if (r <= 0 || h <= 0)
      {
         return std::unexpected("Empty cylinder");
      }
      return std::vector<Point>{{0, 0}, {r, 0}, {r, h}, {0, h}};
   }
   if (shape.type_id != "outline" || o.modifiers.size() != 1 || o.modifiers[0].type_id != "revolve" || !o.modifiers[0].enabled)
   {
      return std::unexpected("Expected a cylinder, torus or revolved outline");
   }
   const auto& args = o.modifiers[0].values;
   if (args.size() < 2 || args[1].x != 360.f)
   {
      return std::unexpected("Only complete revolutions are supported");
   }
   std::vector<Point> loop;
   for (const auto& piece : outlinecurve::pieces(shape.points))
   {
      auto points = outlinecurve::sample(piece, tau / 48);
      for (size_t i = 0; i + 1 < points.size(); ++i)
      {
         loop.emplace_back(points[i].x + args[0].x, points[i].y);
      }
   }
   std::vector<Point> chain;
   for (size_t i = 0; i < loop.size(); i++)
   {
      auto a = loop[i], b = loop[(i + 1) % loop.size()];
      if (a.x > 0 || b.x <= 0)
      {
         continue;
      }
      if (!chain.empty())
      {
         return std::unexpected("Multiple axis crossings");
      }
      chain.emplace_back(0, std::lerp(a.y, b.y, -a.x / (b.x - a.x)));
      for (size_t k = 1; k <= loop.size(); k++)
      {
         a = loop[(i + k) % loop.size()];
         b = loop[(i + k + 1) % loop.size()];
         if (chain.back() != a)
         {
            chain.push_back(a);
         }
         if (b.x <= 0)
         {
            chain.emplace_back(0, std::lerp(a.y, b.y, a.x / (a.x - b.x)));
            break;
         }
      }
   }
   if (chain.size() < 4 || chain.front().y == chain.back().y)
   {
      return std::unexpected("Expected one solid profile spanning the axis");
   }
   if (chain.front().y > chain.back().y)
   {
      std::reverse(chain.begin(), chain.end());
   }
   return chain;
}
}  // namespace

std::expected<PolygonMesh, std::string> revolveMesh(const SceneObject& object, int segments)
{
   if (segments < 8 || segments > 512 || segments % 8)
   {
      return std::unexpected("Segments must be a multiple of eight from 8 to 512");
   }
   Builder b{segments, {}};
   const auto& s = object.shape;
   if (s.type_id == "torus" && object.modifiers.empty() && s.values.size() >= 2)
   {
      const float major = s.values[0].x, minor = s.values[1].x;
      if (major <= minor || minor <= 0)
      {
         return std::unexpected("Expected a ring torus");
      }
      const auto first = b.ring({major + minor, 0});
      auto last = first;
      const int count = std::max(12, segments / 4);
      for (int i = 1; i < count; i++)
      {
         float a = tau * i / count;
         auto next = b.ring({major + minor * std::cos(a), minor * std::sin(a)});
         b.bridge(last, next);
         last = std::move(next);
      }
      b.bridge(last, first);
   }
   else
   {
      auto path = profile(object);
      if (!path)
      {
         return std::unexpected(path.error());
      }
      const auto& p = *path;
      auto last = b.ring(p[1]);
      b.cap(last, p[1], p.front().y, true);
      for (size_t i = 2; i + 1 < p.size(); i++)
      {
         auto next = b.ring(p[i]);
         b.bridge(last, next);
         last = std::move(next);
      }
      b.cap(last, p[p.size() - 2], p.back().y, false);
   }
   const auto triangles = b.mesh.triangulate();
   if (!triangles.isWatertight() || !(triangles.volume() > 0))
   {
      return std::unexpected("Invalid revolved solid");
   }
   return std::move(b.mesh);
}

std::expected<size_t, std::string>
writeRevolvedParts(std::ostream& out, Scene& scene, const std::vector<int>& ids, int segments, const std::string& material_file)
{
   if (ids.empty())
   {
      return std::unexpected("Select at least one part");
   }
   std::ostringstream data;
   if (!material_file.empty())
   {
      data << "mtllib " << material_file << "\n";
   }
   data << std::setprecision(9);
   std::set<int> selected;
   ObjWriter writer;
   size_t total = 0;
   for (int id : ids)
   {
      const auto* o = scene.find(id);
      if (!o || !selected.insert(id).second)
      {
         return std::unexpected("Unknown or duplicate object ID");
      }
      for (auto* parent = scene.parentOf(id); parent; parent = scene.parentOf(parent->id))
      {
         if (!parent->modifiers.empty())
         {
            return std::unexpected("Parent modifiers are unsupported");
         }
      }
      auto part = *o;
      std::erase_if(part.modifiers, [](const auto& mod) { return !mod.enabled; });
      glm::ivec3 count(1);
      glm::vec3 spacing(0);
      if (!part.modifiers.empty() && part.modifiers.back().type_id == "array_grid")
      {
         const auto& args = part.modifiers.back().values;
         if (args.size() < 2)
         {
            return std::unexpected("Incomplete array settings");
         }
         const auto copies = glm::max(glm::floor(args[0] + 0.5f), glm::vec3(1));
         if (!(copies.x * copies.y * copies.z <= 4096))
         {
            return std::unexpected("Too many array copies");
         }
         count = glm::ivec3(copies);
         spacing = args[1];
         part.modifiers.pop_back();
      }
      glm::mat4 local(1);
      if (part.modifiers.size() == 2 && part.modifiers.front().type_id == "transform_2d" && part.modifiers.back().type_id == "extrude")
      {
         const auto& args = part.modifiers.front().values;
         if (args.size() < 2)
         {
            return std::unexpected("Incomplete profile transform");
         }
         Transform transform;
         transform.position = {args[0].x, args[0].y, 0};
         transform.rotation_degrees.z = args[1].x;
         local = transform.toParent();
         part.modifiers.erase(part.modifiers.begin());
      }
      if (part.shape.type_id == "circle" && part.shape.values.size() == 1 && part.modifiers.size() == 1 &&
          part.modifiers[0].type_id == "extrude")
      {
         const auto& args = part.modifiers[0].values;
         if (args.size() < 4 || args[1].x != 0 || args[2].x != 0)
         {
            return std::unexpected("Unsupported circle extrusion");
         }
         if (args[3].x != 0)
         {
            local[3].z -= args[0].x / 2;
         }
         part.shape.type_id = "cylinder";
         part.shape.values.push_back(args[0]);
         part.modifiers.clear();
      }
      auto base =
         part.modifiers.size() == 1 && part.modifiers.front().type_id == "extrude" ? extrudeMesh(part) : revolveMesh(part, segments);
      if (!base)
      {
         return std::unexpected(o->name + ": " + base.error());
      }
      const auto placement = scene.worldMatrix(id);
      for (int z = 0; z < count.z; z++)
      {
         for (int y = 0; y < count.y; y++)
         {
            for (int x = 0; x < count.x; x++)
            {
               auto m = base;
               Transform shift;
               shift.position = spacing * (glm::vec3(x, y, z) - 0.5f * glm::vec3(count - 1));
               const auto world = placement * shift.toParent() * local;
               auto name = o->name;
               if (count != glm::ivec3(1))
               {
                  name += "_" + std::to_string(x) + "_" + std::to_string(y) + "_" + std::to_string(z);
               }
               if (!writer.append(data, *m, world, id, name, !material_file.empty()))
               {
                  return std::unexpected("Invalid OBJ geometry");
               }
               total += m->faces.size();
            }
         }
      }
   }
   if (!(out << data.str()))
   {
      return std::unexpected("Could not write OBJ");
   }
   return total;
}

void writePartMaterials(std::ostream& out, const Scene& scene, const NodeLibrary& library, const std::vector<int>& ids)
{
   for (int id : ids)
   {
      const auto* part = scene.find(id);
      if (!part)
      {
         continue;
      }
      glm::vec3 color(0.75f), emission(0);
      float roughness = 0.5f, metallic = 0, strength = 0;
      for (const auto& layer : part->material)
      {
         if (!layer.look.enabled)
         {
            continue;
         }
         const auto* type = library.find(layer.look.type_id);
         if (!type)
         {
            continue;
         }
         for (size_t i = 0; i < type->parameters.size(); ++i)
         {
            const auto& spec = type->parameters[i];
            const auto v = i < layer.look.values.size() ? layer.look.values[i] : spec.default_value;
            if (spec.name == "color")
            {
               color = v;
            }
            if (spec.name == "roughness")
            {
               roughness = std::clamp(v.x, 0.f, 1.f);
            }
            if (spec.name == "metallic")
            {
               metallic = std::clamp(v.x, 0.f, 1.f);
            }
            if (spec.name == "strength")
            {
               strength = v.x;
            }
         }
         // MTL cannot evaluate the procedural screen artwork.
         if (type->id == "screen")
         {
            color = {0.012f, 0.017f, 0.022f};
            roughness = 0.16f;
         }
         if (type->id == "glow")
         {
            emission = color * strength;
            color *= 0.2f;
         }
         break;
      }
      const auto rgb = [&](const char* name, glm::vec3 v) { out << name << " " << v.x << " " << v.y << " " << v.z << "\n"; };
      out << "newmtl part_" << id << "\n";
      rgb("Kd", color);
      rgb("Ks", glm::mix(glm::vec3(0.04f), color, metallic));
      rgb("Ke", emission);
      out << "Ns " << std::min(1000.f, 2.f / std::max(0.001f, roughness * roughness) - 2.f) << "\nPr " << roughness << "\nPm " << metallic
          << "\nillum 2\n\n";
   }
}

bool ObjWriter::append(std::ostream& data, PolygonMesh& mesh, const glm::mat4& world, int id, std::string name, bool materials)
{
   data << std::setprecision(9);
   const float det = glm::determinant(glm::mat3(world));
   if (det == 0)
   {
      return false;
   }
   std::replace_if(name.begin(), name.end(), [](char c) { return c == '\r' || c == '\n' || c == ' '; }, '_');
   data << "o " << id << "_" << name << "\n";
   if (materials)
   {
      data << "usemtl part_" << id << "\n";
   }
   for (auto& p : mesh.positions)
   {
      p = glm::vec3(world * glm::vec4(p, 1));
      data << "v " << p.x << " " << p.y << " " << p.z << "\n";
   }
   // Smooth within a patch and split corner normals across sharp changes.
   std::vector<size_t> smooth(mesh.positions.size());
   std::vector<std::vector<glm::vec3>> adjacent(mesh.positions.size());
   std::vector<glm::vec3> normals;
   for (auto& f : mesh.faces)
   {
      auto& v = f.corners;
      const bool quad = f.quad();
      if (det < 0)
      {
         if (quad)
         {
            std::swap(v[1], v[3]);
         }
         else
         {
            std::swap(v[0], v[1]);
         }
      }
      const auto& p = mesh.positions;
      const auto n = glm::normalize(glm::cross(p[v[2]] - p[v[0]], p[v[3]] - p[v[1]]));
      if (!std::isfinite(n.x))
      {
         return false;
      }
      normals.push_back(n);
      for (auto i : std::span(v).first(quad ? 4 : 3))
      {
         adjacent[i].push_back(n);
      }
   }
   for (size_t t = 0; t < mesh.faces.size(); t++)
   {
      std::array<size_t, 4> refs;
      int corner = 0;
      for (auto i : std::span(mesh.faces[t].corners).first(mesh.faces[t].quad() ? 4 : 3))
      {
         if (smooth[i])
         {
            refs[corner++] = smooth[i];
            continue;
         }
         bool all = true;
         glm::vec3 sum(0);
         for (auto n : adjacent[i])
         {
            if (glm::dot(n, normals[t]) > std::cos(glm::radians(40.f)))
            {
               sum += n;
            }
            else
            {
               all = false;
            }
         }
         if (all &&
             std::ranges::all_of(
                adjacent[i],
                [&](glm::vec3 a)
                { return std::ranges::all_of(adjacent[i], [&](glm::vec3 b) { return glm::dot(a, b) > std::cos(glm::radians(40.f)); }); }
             ))
         {
            smooth[i] = nid;
         }
         refs[corner++] = nid++;
         auto n = glm::normalize(sum);
         data << "vn " << n.x << " " << n.y << " " << n.z << "\n";
      }
      corner = 0;
      data << "f";
      for (auto i : std::span(mesh.faces[t].corners).first(mesh.faces[t].quad() ? 4 : 3))
      {
         data << " " << offset + i << "//" << refs[corner++];
      }
      data << "\n";
   }
   offset += mesh.positions.size();

   return data.good();
}
