#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>

#include "check.h"
#include "core/nodelibrary.h"
#include "core/scene.h"
#include "core/scenejson.h"
#include "core/textoutline.h"

// Letters are solid where the font is and open in their holes; capitals are one unit high around y = 0.
TEST_CASE(textLettersHaveHolesAndCapitalHeight)
{
   const auto o = textoutline::pieces("O", 0.0f, textoutline::Alignment::Centre);
   CHECK(!o.empty());
   float left = 1e9f, right = -1e9f, bottom = 1e9f, top = -1e9f;
   for (const auto& piece : o)
   {
      left = std::min(left, piece.start.x);
      right = std::max(right, piece.start.x);
      bottom = std::min(bottom, piece.start.y);
      top = std::max(top, piece.start.y);
   }
   CHECK(std::abs(0.5f * (left + right)) < 0.02f);                       // centred
   CHECK((top - bottom) > 0.95f && (top - bottom) < 1.1f);               // round letters overshoot the capital height a little
   CHECK(outlinecurve::signedDistance(o, {0.0f, 0.0f}) > 0.0f);          // the hole
   CHECK(outlinecurve::signedDistance(o, {left + 0.04f, 0.0f}) < 0.0f);  // the stroke
   CHECK(outlinecurve::signedDistance(o, {right + 0.1f, 0.0f}) > 0.0f);  // beside the letter
}

// The text is saved with the scene and comes back unchanged, including a second line and non-ASCII letters.
TEST_CASE(textIsSavedWithTheScene)
{
   NodeLibrary library;
   library.loadEmbedded();
   const auto file = nlohmann::json::parse(R"({"format": "isoform-scene", "version": 1, "next_id": 2, "objects": [
      {"id": 1, "name": "Sign", "operation": {"type": "union"}, "shape": {"type": "text", "values": {"text": "Hello\nw\u00f6rld"}}}]})");
   Scene scene;
   std::string error;
   CHECK(sceneFromJson(file, library, scene, error));
   Scene again;
   CHECK(sceneFromJson(sceneToJson(scene, library), library, again, error));
   CHECK((again.find(1) != nullptr) && (again.find(1)->shape.text == "Hello\nw\xc3\xb6rld"));
}
