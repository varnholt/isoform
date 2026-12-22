#include <algorithm>
#include <glm/glm.hpp>
#include <sstream>
#include "check.h"
#include "core/revolvemesh.h"

namespace
{
SceneObject mushroom()
{
   SceneObject part;
   part.shape.type_id = "outline";
   part.shape.points = {{-1, 0, 0}, {3, 0, 0}, {3, 5, 0}, {8, 5, 0}, {8, 8, 0}, {6, 9, 0}, {0, 8, 0}, {-1, 8, 0}};
   NodeInstance revolve;
   revolve.type_id = "revolve";
   revolve.values = {{0, 0, 0}, {360, 0, 0}};
   part.modifiers.push_back(revolve);
   return part;
}
}  // namespace

TEST_CASE(revolvedRimFollowsProfileEdits)
{
   auto part = mushroom();
   for (float r : {8.f, 9.5f})
   {
      part.shape.points[3].x = part.shape.points[4].x = r;
      auto result = revolveMesh(part, 32);
      CHECK(result.has_value());
      if (!result)
      {
         continue;
      }
      CHECK(result->triangulate().isWatertight());
      CHECK(std::ranges::all_of(result->faces, [](const auto& face) { return face.quad(); }));
      for (float z : {5.f, 8.f})
      {
         CHECK(
            std::ranges::count_if(result->positions, [&](auto p) { return p.z == z && std::abs(glm::length(glm::vec2(p)) - r) < 1e-4f; }) ==
            32
         );
      }
      std::reverse(part.shape.points.begin(), part.shape.points.end());
      CHECK(revolveMesh(part, 32)->positions == result->positions);
      std::reverse(part.shape.points.begin(), part.shape.points.end());
   }
   CHECK(!revolveMesh(part, 7));
   part.modifiers.front().values[1].x = 180;
   CHECK(!revolveMesh(part));
}

TEST_CASE(revolvedPartsPreserveBasePivotAndRingHole)
{
   SceneObject part;
   part.shape.type_id = "cylinder";
   part.shape.values = {{4, 0, 0}, {3, 0, 0}};
   auto solid = revolveMesh(part);
   CHECK(solid && solid->triangulate().isWatertight());
   if (!solid)
   {
      return;
   }
   for (auto p : solid->positions)
   {
      CHECK(p.z == 0 || p.z == 3);
   }
   part.shape.type_id = "torus";
   auto ring = revolveMesh(part);
   CHECK(ring && ring->triangulate().isWatertight());
   CHECK(ring && ring->faces.size() == ring->positions.size());
}

TEST_CASE(revolvedObjPreservesSeparatePartsAndRejectsUnsupportedSelection)
{
   Scene scene;
   auto part = mushroom();
   part.name = "Thumb stick";
   part.transform.position.x = 30;
   part.transform.scale.x = -1;
   int a = scene.insert(part, 0, 0);
   part.transform.position.x = -30;
   int b = scene.insert(part, 0, 1);
   std::ostringstream out;
   auto result = writeRevolvedParts(out, scene, {a, b}, 16);
   CHECK(result && *result == 2 * revolveMesh(part, 16)->faces.size());
   CHECK(out.str().contains("o " + std::to_string(a) + "_Thumb_stick"));
   CHECK(out.str().contains("o " + std::to_string(b) + "_Thumb_stick"));
   CHECK(out.str().contains("vn "));
   CHECK(!out.str().contains("nan"));
   std::ostringstream invalid;
   CHECK(!writeRevolvedParts(invalid, scene, {a, 9999}));
   CHECK(invalid.str().empty());
}

TEST_CASE(profileArrayAppliesLocalTransformBeforeSpacing)
{
   Scene scene;
   SceneObject part;
   part.shape.type_id = "circle";
   part.shape.values = {{1, 0, 0}};
   NodeInstance move, extrude, array;
   move.type_id = "transform_2d";
   move.values = {{2, 0, 0}, {90, 0, 0}};
   extrude.type_id = "extrude";
   extrude.values = {{2, 0, 0}, {0, 0, 0}, {0, 0, 0}, {1, 0, 0}};
   array.type_id = "array_grid";
   array.values = {{2, 1, 1}, {10, 1, 1}};
   part.modifiers = {move, extrude, array};
   part.transform.position = {0, 0, 10};
   const auto id = scene.insert(part, 0, 0);
   std::ostringstream stream;
   auto result = writeRevolvedParts(stream, scene, {id}, 16);
   CHECK(result.has_value());
   std::istringstream input(stream.str());
   std::string line;
   int objects = 0;
   glm::vec3 lo(1000), hi(-1000);
   while (std::getline(input, line))
   {
      if (line.starts_with("o "))
      {
         ++objects;
      }
      if (!line.starts_with("v "))
      {
         continue;
      }
      std::istringstream vertex(line.substr(2));
      glm::vec3 v;
      vertex >> v.x >> v.y >> v.z;
      lo = glm::min(lo, v);
      hi = glm::max(hi, v);
   }
   CHECK(objects == 2);
   CHECK(glm::length(lo - glm::vec3(-4, -1, 9)) < 1e-4f);
   CHECK(glm::length(hi - glm::vec3(8, 1, 11)) < 1e-4f);
   scene.find(id)->modifiers.back().values[0].x = 5000;
   CHECK(!writeRevolvedParts(stream, scene, {id}));
}

TEST_CASE(profileObjLinksMaterialForEachArrayCopy)
{
   NodeLibrary lib;
   lib.loadEmbedded();
   Scene scene;
   auto part = mushroom();
   MaterialLayer layer;
   layer.look = NodeInstance::fromType(*lib.find("glow"));
   layer.look.values[0] = {1, 0.5f, 0};
   layer.look.values[1].x = 2;
   part.material.push_back(layer);
   NodeInstance array;
   array.type_id = "array_grid";
   array.values = {{2, 1, 1}, {30, 1, 1}};
   part.modifiers.push_back(array);
   const int id = scene.insert(part, 0, 0);
   std::ostringstream obj, mtl;
   CHECK(writeRevolvedParts(obj, scene, {id}, 16, "sample.mtl").has_value());
   writePartMaterials(mtl, scene, lib, {id});
   const auto name = "part_" + std::to_string(id);
   CHECK(obj.str().starts_with("mtllib sample.mtl\n"));
   CHECK(obj.str().contains("usemtl " + name));
   CHECK(obj.str().find("usemtl ") != obj.str().rfind("usemtl "));
   CHECK(mtl.str().contains("newmtl " + name));
   CHECK(mtl.str().contains("Ke 2 1 0"));
}

TEST_CASE(objMixedFacesHaveThreeOrFourDistinctIndices)
{
   PolygonMesh mesh;
   mesh.positions = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {2, 0, 0}};
   mesh.faces = {{{0, 1, 2, 3}}, {{1, 4, 2, 2}}};
   for (float sign : {1.f, -1.f})
   {
      auto copy = mesh;
      ObjWriter writer;
      glm::mat4 world(1);
      world[0][0] = sign;
      std::ostringstream data;
      CHECK(writer.append(data, copy, world, 1, "mixed", true));
      std::istringstream input(data.str());
      std::string line;
      int count = 0;
      while (std::getline(input, line))
      {
         if (!line.starts_with("f "))
         {
            continue;
         }
         CHECK(std::count(line.begin(), line.end(), ' ') == (count == 0 ? 4 : 3));
         ++count;
      }
      CHECK(count == 2);
      CHECK(data.str().find("nan") == std::string::npos);
   }
}

TEST_CASE(deckProfilesKeepFlatFacesAndCircularLoops)
{
   for (const std::string type :
        {"steam_deck_stick",
         "steam_deck_glass",
         "steam_deck_display",
         "steam_deck_trackpad",
         "steam_deck_pill_small",
         "steam_deck_pill_wide"})
   {
      SceneObject part;
      part.shape.type_id = type;
      auto result = profileMesh(part);
      CHECK(result.has_value());
      if (!result)
      {
         continue;
      }
      const auto mesh = result->triangulate();
      CHECK(mesh.isWatertight());
      CHECK(mesh.volume() > 0);
      CHECK(std::ranges::all_of(result->faces, [](const auto& face) { return face.quad(); }));
      if (type == "steam_deck_stick")
      {
         CHECK(mesh.triangleCount() < 2400);
         for (auto [r, z] : {std::pair{8.05f, 9.45f}, std::pair{4.7285f, 8.0642f}})
         {
            CHECK(
               std::ranges::count_if(
                  result->positions, [&](auto p) { return std::abs(p.z - z) < 1e-4f && std::abs(glm::length(glm::vec2(p)) - r) < 1e-4f; }
               ) == 32
            );
         }
      }
      else
      {
         CHECK(mesh.triangleCount() < 300);
         if (type == "steam_deck_display")
         {
            CHECK(std::ranges::none_of(result->positions, [](auto p) { return std::abs(p.x) < 74 && std::abs(p.y) < 46; }));
         }
      }
      part.modifiers.emplace_back().type_id = "twist";
      CHECK(!profileMesh(part));
   }
}
