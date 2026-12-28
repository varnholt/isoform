#include <cmath>
#include <nlohmann/json.hpp>

#include "check.h"
#include "core/colortext.h"
#include "core/scenecheck.h"
#include "core/scenejson.h"

namespace
{
using json = nlohmann::json;

constexpr auto tolerance = 1e-3f;

bool near(const glm::vec3& a, const glm::vec3& b)
{
   return (std::abs(a.x - b.x) < tolerance) && (std::abs(a.y - b.y) < tolerance) && (std::abs(a.z - b.z) < tolerance);
}

// the linear values of sRGB #ff8800, an orange
const glm::vec3 orange(1.0f, 0.2462f, 0.0f);

json basicScene(const json& color)
{
   return json::parse(R"({"format": "isoform-scene", "version": 1, "objects": [
      {"id": 1, "kind": "shape", "operation": {"type": "union"}, "shape": {"type": "sphere", "values": {"radius": 10}},
       "material": [{"look": {"type": "basic", "values": {}}}]}]})")
      .patch(json::array({{{"op", "add"}, {"path", "/objects/0/material/0/look/values/color"}, {"value", color}}}));
}

glm::vec3 loadedColor(const json& scene_json)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   std::string error;
   CHECK(sceneFromJson(scene_json, library, scene, error));
   const auto& look = scene.find(1)->material.front().look;
   return look.values.at(static_cast<std::size_t>(library.find("basic")->parameterIndex("color")));
}
}  // namespace

TEST_CASE(colour_text_reads_hex_and_srgb_as_a_colour_picker_shows_them)
{
   CHECK(near(*colortext::parseColor("#ff8800"), orange));
   CHECK(near(*colortext::parseColor("#FF8800"), orange));
   CHECK(near(*colortext::parseColor("#f80"), orange));
   CHECK(near(*colortext::parseColor("srgb:255,136,0"), orange));
   CHECK(near(*colortext::parseColor("srgb:1,0.5333,0"), orange));
   CHECK(near(*colortext::parseColor("#000000"), glm::vec3(0.0f)));
   CHECK(near(*colortext::parseColor("#ffffff"), glm::vec3(1.0f)));
   // mid grey on screen is about a fifth of the light
   CHECK(std::abs(colortext::parseColor("#808080")->x - 0.2158f) < tolerance);
}

TEST_CASE(colour_text_keeps_linear_numbers_as_they_are)
{
   CHECK(near(*colortext::parseColor("0.6,0.25,0.03"), glm::vec3(0.6f, 0.25f, 0.03f)));
   CHECK(near(*colortext::parseColor("linear:0.6,0.25,0.03"), glm::vec3(0.6f, 0.25f, 0.03f)));
   // a light may be brighter than 1
   CHECK(near(*colortext::parseColor("linear:2,2,2"), glm::vec3(2.0f)));
}

TEST_CASE(colour_text_refuses_what_is_not_a_colour)
{
   CHECK(!colortext::parseColor("#ff88").has_value());
   CHECK(!colortext::parseColor("#gg8800").has_value());
   CHECK(!colortext::parseColor("orange").has_value());
   CHECK(!colortext::parseColor("1,2").has_value());
   CHECK(!colortext::parseColor("srgb:-1,0,0").has_value());
   CHECK(!colortext::parseColor("").has_value());
}

TEST_CASE(colour_shows_as_the_hex_a_colour_picker_would)
{
   CHECK(colortext::hexFromLinear(orange) == "#ff8800");
   CHECK(colortext::hexFromLinear(*colortext::parseColor("#1a2b3c")) == "#1a2b3c");
   // the "orange" written as linear numbers is a much lighter colour on screen
   CHECK(colortext::hexFromLinear(glm::vec3(0.6f, 0.25f, 0.03f)) == "#cb8930");
   CHECK(colortext::hexFromLinear(glm::vec3(2.0f, -1.0f, 0.0f)) == "#ff0000");
}

TEST_CASE(scene_file_takes_a_material_colour_as_hex_or_srgb_and_stores_it_linear)
{
   CHECK(near(loadedColor(basicScene("#ff8800")), orange));
   CHECK(near(loadedColor(basicScene({{"srgb", {255, 136, 0}}})), orange));
   CHECK(near(loadedColor(basicScene({{"linear", {0.6, 0.25, 0.03}}})), glm::vec3(0.6f, 0.25f, 0.03f)));
   // number lists stay linear, as every saved scene has them
   CHECK(near(loadedColor(basicScene({0.6, 0.25, 0.03})), glm::vec3(0.6f, 0.25f, 0.03f)));

   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   std::string error;
   CHECK(sceneFromJson(basicScene("#ff8800"), library, scene, error));
   const auto saved = sceneToJson(scene, library);
   const auto& written = saved["objects"][0]["material"][0]["look"]["values"]["color"];
   CHECK(written.is_array() && (written.size() == 3));
   CHECK(near(glm::vec3(written[0].get<float>(), written[1].get<float>(), written[2].get<float>()), orange));
}

TEST_CASE(scene_check_names_the_colour_forms_for_a_wrong_colour)
{
   NodeLibrary library;
   library.loadEmbedded();
   CHECK(checkSceneJson(basicScene("#ff8800"), library).empty());
   CHECK(checkSceneJson(basicScene({{"srgb", {255, 136, 0}}}), library).empty());
   const auto problems = checkSceneJson(basicScene("orange"), library);
   CHECK(problems.size() == 1);
   CHECK(!problems.empty() && (problems.front().find("#ff8800") != std::string::npos));
}

TEST_CASE(scene_file_takes_a_light_colour_as_hex)
{
   NodeLibrary library;
   library.loadEmbedded();
   const auto data = json::parse(R"({"format": "isoform-scene", "version": 1, "objects": [
      {"id": 1, "kind": "light", "operation": {"type": "union"}, "light": {"type": "point", "color": "#ff8800"}}]})");
   CHECK(checkSceneJson(data, library).empty());
   Scene scene;
   std::string error;
   CHECK(sceneFromJson(data, library, scene, error));
   CHECK(near(scene.find(1)->light.color, orange));
}
