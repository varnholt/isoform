#include <algorithm>
#include <cmath>
#include <functional>
#include <glm/glm.hpp>
#include <numbers>
#include "check.h"
#include "core/deformmesh.h"
#include "core/nodelibrary.h"
#include "cpusdf/cpuscene.h"

namespace
{

// CPU copies of the shader code in library/primitives and library/modifiers, kept apart from deformmesh.cpp so the
// tests check the mesh against the shaders, not against the code that made it.

float radians(float degrees)
{
   return degrees * std::numbers::pi_v<float> / 180.f;
}

float sphereSdf(glm::vec3 p, float radius)
{
   return glm::length(p) - radius;
}

float boxSdf(glm::vec3 p, float length, float width, float height)
{
   const glm::vec3 q = glm::abs(p - glm::vec3(0, 0, 0.5f * height)) - 0.5f * glm::vec3(width, length, height);
   return glm::length(glm::max(q, 0.f)) + std::min(std::max(q.x, std::max(q.y, q.z)), 0.f);
}

float ellipsoidSdf(glm::vec3 p, glm::vec3 radii)
{
   const float k0 = glm::length(p / radii), k1 = glm::length(p / (radii * radii));
   return k0 * (k0 - 1.f) / std::max(k1, 1e-9f);
}

float taperScale(float z, float amount, float height, float curve = 1)
{
   return 1.f - amount * std::pow(std::clamp(z / height + 0.5f, 0.f, 1.f), curve);
}

// the taper's shader adjust, without easing
float taperAdjust(float d, glm::vec3 p, float amount, float height, float curve = 1)
{
   const float s = taperScale(p.z, amount, height, curve);
   const float reach = std::abs(d) * std::min(s, 1.f);
   const float lo = std::clamp((p.z - reach) / height + 0.5f, 0.f, 1.f);
   const float hi = std::clamp((p.z + reach) / height + 0.5f, 0.f, 1.f);
   const float rate = (lo == hi) ? 0.f : std::abs(amount) * curve * std::pow(std::max(hi, 1e-6f), curve - 1) / height;
   const float shear = glm::length(glm::vec2(p)) * rate / s;
   const float step = std::abs(d) * s / (std::sqrt(1.f + shear * shear + s * s) + std::abs(d) * rate);
   return (d < 0 ? -1.f : 1.f) * std::min(step, reach);
}

glm::vec3 elongateWarp(glm::vec3 p, glm::vec3 amount)
{
   return p - glm::clamp(p, -0.5f * amount, 0.5f * amount);
}

float shellAdjust(float d, float thickness)
{
   return std::abs(d + 0.5f * thickness) - 0.5f * thickness;
}

NodeInstance node(const std::string& type, std::vector<glm::vec3> values)
{
   NodeInstance instance;
   instance.type_id = type;
   instance.values = std::move(values);
   return instance;
}

SceneObject shape(const std::string& type, std::vector<glm::vec3> values, std::vector<NodeInstance> modifiers)
{
   SceneObject object;
   object.shape = node(type, std::move(values));
   object.modifiers = std::move(modifiers);
   return object;
}

glm::vec3 centre(const PolygonMesh& mesh, const PolygonFace& face)
{
   glm::vec3 sum(0);
   for (int k = 0; k < face.cornerCount(); ++k)
   {
      sum += mesh.positions[face.corners[k]];
   }
   return sum / static_cast<float>(face.cornerCount());
}

struct Measure
{
   bool closed = false;
   double volume = 0;
   float quads = 0;         //!< share of faces that are quads
   float worst_corner = 0;  //!< largest |field| at a corner
   float worst_centre = 0;  //!< largest |field| at a face centre
};

Measure measure(const PolygonMesh& mesh, const std::function<float(glm::vec3)>& field)
{
   Measure m;
   const auto triangles = mesh.triangulate();
   m.closed = triangles.isWatertight();
   m.volume = triangles.volume();
   m.quads = static_cast<float>(std::ranges::count_if(mesh.faces, [](const PolygonFace& f) { return f.quad(); })) /
             static_cast<float>(mesh.faces.size());
   for (const auto& p : mesh.positions)
   {
      m.worst_corner = std::max(m.worst_corner, std::abs(field(p)));
   }
   for (const auto& face : mesh.faces)
   {
      const auto c = centre(mesh, face);
      m.worst_centre = std::max(m.worst_centre, std::abs(field(c)));
   }
   return m;
}

bool good(const Measure& m, float corner_tolerance, float centre_tolerance)
{
   return m.closed && (m.volume > 0) && (m.quads > 0.9f) && (m.worst_corner < corner_tolerance) && (m.worst_centre < centre_tolerance);
}

}  // namespace

TEST_CASE(stretchedBoxSplitsAndFillsTheGapWithEvenRows)
{
   // a 4 x 4 x 4 box stretched by 6 along X: the gap gets rows of quads, every corner stays on the surface
   const auto object = shape("box", {glm::vec3(4), glm::vec3(4), glm::vec3(4)}, {node("elongate", {{6, 0, 0}})});
   const auto result = deformedMesh(object, 1.f, 32, false);
   CHECK(result.has_value());
   const auto m = measure(result->mesh, [](glm::vec3 p) { return boxSdf(elongateWarp(p, {6, 0, 0}), 4, 4, 4); });
   CHECK(good(m, 1e-4f, 1e-4f));
   CHECK(m.quads == 1.f);
   CHECK(std::abs(m.volume - 10.0 * 4 * 4) < 1e-3);
}

TEST_CASE(stretchedSphereBecomesACapsuleOnItsSurface)
{
   const glm::vec3 amount(0, 5, 3);
   const auto object = shape("sphere", {glm::vec3(3, 0, 0), glm::vec3(0), glm::vec3(0)}, {node("elongate", {amount})});
   const auto result = deformedMesh(object, 0.6f, 32);
   CHECK(result.has_value());
   // the forward map already put the corners almost on the surface; snapping only removed the chord sag
   CHECK(result->largest_snap < 0.05f);
   const auto m = measure(result->mesh, [&](glm::vec3 p) { return sphereSdf(elongateWarp(p, amount), 3); });
   CHECK(good(m, 1e-4f, 0.6f * 0.6f / 3));
}

TEST_CASE(taperedBoxCornersLieOnTheTaperedSurface)
{
   const auto object =
      shape("box", {glm::vec3(6), glm::vec3(4), glm::vec3(10)}, {node("taper", {{0.6f, 0, 0}, {10, 0, 0}, {1, 0, 0}, {0, 0, 0}})});
   const auto result = deformedMesh(object, 0.5f, 32, false);
   CHECK(result.has_value());
   const auto field = [](glm::vec3 p)
   {
      const glm::vec3 q(glm::vec2(p) / taperScale(p.z, 0.6f, 10), p.z);
      return taperAdjust(boxSdf(q, 6, 4, 10), p, 0.6f, 10);
   };
   CHECK(good(measure(result->mesh, field), 1e-4f, 1e-3f));
}

TEST_CASE(twistedBoxFollowsTheTurningSides)
{
   // a quarter turn over the box's height: straight rows become helices, so the quads are refined first
   const auto object = shape("box", {glm::vec3(4), glm::vec3(4), glm::vec3(10)}, {node("twist", {{90, 0, 0}, {10, 0, 0}})});
   const auto result = deformedMesh(object, 0.5f, 32, false);
   CHECK(result.has_value());
   const auto field = [](glm::vec3 p)
   {
      const float a = -radians(90) * p.z / 10;
      const glm::vec3 q(std::cos(a) * p.x - std::sin(a) * p.y, std::sin(a) * p.x + std::cos(a) * p.y, p.z);
      return boxSdf(q, 4, 4, 10) / std::sqrt(1.f + std::pow(radians(90) / 10, 2.f) * (p.x * p.x + p.y * p.y));
   };
   CHECK(good(measure(result->mesh, field), 1e-4f, 0.02f));
}

TEST_CASE(bentBarFollowsTheBend)
{
   const auto object = shape("box", {glm::vec3(2), glm::vec3(20), glm::vec3(2)}, {node("bend", {{60, 0, 0}, {20, 0, 0}})});
   const auto result = deformedMesh(object, 0.5f, 32, false);
   CHECK(result.has_value());
   const auto field = [](glm::vec3 p)
   {
      const float a = radians(60) * p.x / 20;
      const glm::vec3 q(std::cos(a) * p.x + std::sin(a) * p.z, p.y, -std::sin(a) * p.x + std::cos(a) * p.z);
      return boxSdf(q, 2, 20, 2) / (1.f + radians(60) / 20 * glm::length(glm::vec2(p.x, p.z)));
   };
   CHECK(good(measure(result->mesh, field), 1e-4f, 0.02f));
}

TEST_CASE(inflatedSphereGrowsByTheOffset)
{
   const auto object = shape("sphere", {glm::vec3(4, 0, 0), glm::vec3(0), glm::vec3(0)}, {node("inflate", {{1.5f, 0, 0}})});
   const auto result = deformedMesh(object, 0.6f, 32);
   CHECK(result.has_value());
   CHECK(result->largest_snap < 0.05f);
   const auto m = measure(result->mesh, [](glm::vec3 p) { return sphereSdf(p, 4) - 1.5f; });
   CHECK(good(m, 1e-4f, 0.6f * 0.6f / 5.5f));
}

TEST_CASE(shelledBoxHasAnInnerWallFacingIn)
{
   const auto object = shape("box", {glm::vec3(6), glm::vec3(6), glm::vec3(6)}, {node("shell", {{1, 0, 0}})});
   const auto result = deformedMesh(object, 1.f, 32, false);
   CHECK(result.has_value());
   const auto m = measure(result->mesh, [](glm::vec3 p) { return shellAdjust(boxSdf(p, 6, 6, 6), 1); });
   CHECK(good(m, 1e-4f, 1e-4f));
   CHECK(std::abs(m.volume - (216.0 - 64.0)) < 1e-2);
}

TEST_CASE(toyPlaneHullStretchedAndTaperedLiesOnItsSurface)
{
   // the toy plane's hull (examples/toy_plane.isoform): an ellipsoid stretched across and tapered along its length
   const glm::vec3 radii(39.3f, 22.7f, 149), amount(0, 30.8f, 0);
   const auto object =
      shape("ellipsoid", {radii}, {node("elongate", {amount}), node("taper", {{0.05f, 0, 0}, {298, 0, 0}, {1, 0, 0}, {0, 0, 0}})});
   const float edge = 6;
   const auto result = deformedMesh(object, edge, 32);
   CHECK(result.has_value());
   CHECK(result->largest_snap < 0.05f * edge);
   const auto field = [&](glm::vec3 p)
   {
      const glm::vec3 tapered(glm::vec2(p) / taperScale(p.z, 0.05f, 298), p.z);
      return taperAdjust(ellipsoidSdf(elongateWarp(tapered, amount), radii), p, 0.05f, 298);
   };
   // the tips of this long ellipsoid curve tightly (radius 22.7^2 / 149 across): the edges there are cut finer
   // until their middles stay on the surface, so no face sags much even at 6 mm quads
   const auto m = measure(result->mesh, field);
   CHECK(good(m, 1e-3f, 0.05f * edge));
}

TEST_CASE(toyPlaneCanopyShellHasBothWallsOnTheSurface)
{
   // the toy plane's canopy: stretched, tapered late (curve 2) and hollowed to a thin wall
   const glm::vec3 radii(33, 44, 46), amount(0, 10, 33);
   const float thickness = 0.8f, edge = 4;
   const auto object = shape(
      "ellipsoid",
      {radii},
      {node("elongate", {amount}), node("taper", {{0.7f, 0, 0}, {125, 0, 0}, {2, 0, 0}, {0, 0, 0}}), node("shell", {{thickness, 0, 0}})}
   );
   const auto result = deformedMesh(object, edge, 32);
   CHECK(result.has_value());
   const auto field = [&](glm::vec3 p)
   {
      const glm::vec3 tapered(glm::vec2(p) / taperScale(p.z, 0.7f, 125, 2), p.z);
      const float d = ellipsoidSdf(elongateWarp(tapered, amount), radii);
      return shellAdjust(taperAdjust(d, p, 0.7f, 125, 2), thickness);
   };
   const auto m = measure(result->mesh, field);
   CHECK(good(m, 1e-3f, 0.05f * edge));
   // The inner wall sits where the shader's tapered field puts it: under the narrow top the taper's distance
   // estimate is short, so the shader draws a wall up to 1 / scale times the thickness there.
   CHECK(result->largest_snap < 3 * thickness);
}

TEST_CASE(anyShapeTheCpuCodeKnowsIsSnappedAndRefined)
{
   // a capsule has no distance of its own in deformmesh.cpp: the CPU copies of the library nodes supply it
   NodeLibrary library;
   CHECK(library.loadEmbedded().empty());
   const auto object = shape(
      "capsule",
      {{3, 0, 0}, {14, 0, 0}},
      {node("taper", {{0.4f, 0, 0}, {14, 0, 0}, {1, 0, 0}, {0, 0, 0}}),
       node("twist", {{60, 0, 0}, {14, 0, 0}}),
       node("shell", {{0.5f, 0, 0}})}
   );
   const auto distance_of = [&](const SceneObject& lone) { return localObjectDistance(lone, library); };
   const float edge = 0.8f;
   const auto result = deformedMesh(object, edge, 32, true, distance_of);
   CHECK(result.has_value());
   CHECK(result->largest_snap > 0);  // the corners were moved onto the CPU surface
   const auto field = localObjectDistance(object, library);
   CHECK(static_cast<bool>(field));
   CHECK(good(measure(result->mesh, field), 1e-3f, 0.05f * edge));
}

TEST_CASE(deformersBelowAnUnmappedModifierAreRefused)
{
   const auto object =
      shape("sphere", {glm::vec3(3, 0, 0), glm::vec3(0), glm::vec3(0)}, {node("taper", {{0.5f, 0, 0}, {10, 0, 0}}), node("ripple", {})});
   CHECK(!hasDeformingModifiers(object));
   CHECK(!deformedMesh(object, 0.5f).has_value());
   CHECK(hasDeformingModifiers(shape("sphere", {glm::vec3(3, 0, 0), glm::vec3(0), glm::vec3(0)}, {node("twist", {{90, 0, 0}, {10, 0, 0}})}))
   );
}
