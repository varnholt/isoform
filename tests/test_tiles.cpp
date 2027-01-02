#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <string>

#include "check.h"
#include "core/embeddedfiles.h"
#include "core/iconpicture.h"
#include "core/tilesubject.h"

namespace
{
using iconpicture::Hit;
using iconpicture::Part;

iconpicture::Picture square(int size, int from, int to)
{
   iconpicture::Picture picture{size, std::vector<Hit>(static_cast<std::size_t>(size) * size)};
   for (int y = from; y < to; ++y)
   {
      for (int x = from; x < to; ++x)
      {
         picture.hits[static_cast<std::size_t>(y) * size + x] = {Part::Colour, static_cast<std::uint8_t>((x < size / 2) ? 0 : 2)};
      }
   }
   return picture;
}
}  // namespace

#ifndef __EMSCRIPTEN__  // the browser has no source folder to compare with
// When this fails, a shape changed after its picture was made: run `python tools/build.py --target tiles` on a computer
// with a graphics card, look at the new pictures in resources/tiles and commit them.
TEST_CASE(everyTileHasAPictureThatIsUpToDate)
{
   NodeLibrary library;
   library.loadEmbedded();
   const std::filesystem::path source(SOURCE_FOLDER);
   const auto subjects = tilesubject::shipped(library, source / "resources/icons");
   CHECK(subjects.has_value());
   std::ifstream file(source / tilesubject::keys_path);
   const auto keys = nlohmann::json::parse(file).get<std::map<std::string, std::string>>();
   for (const auto& subject : *subjects)
   {
      const auto kept = keys.find(subject.id);
      const bool current = (kept != keys.end()) && (kept->second == subject.key);
      if (!current)
      {
         std::printf("  the picture of %s is out of date: build the target \"tiles\"\n", subject.id.c_str());
      }
      CHECK(current);
      CHECK(!embeddedText(tilesubject::picturePath(subject.id)).empty());
   }
   CHECK(keys.size() == subjects->size());
}
#endif

TEST_CASE(aTileKeyFollowsTheShapeAndNotItsWords)
{
   NodeLibrary library;
   library.loadEmbedded();
   auto box = *library.find("box");
   const auto key = tilesubject::forNode(box, library).key;
   box.category = "Elsewhere";
   CHECK(tilesubject::forNode(box, library).key == key);
   box.parameters.front().default_value.x += 1.0f;
   CHECK(tilesubject::forNode(box, library).key != key);
}

TEST_CASE(aPictureSurvivesItsFile)
{
   const auto picture = square(40, 10, 30);
   const auto read = iconpicture::fromGreys(iconpicture::toGreys(picture));
   CHECK(read.size == picture.size);
   CHECK(iconpicture::toGreys(read) == iconpicture::toGreys(picture));
   CHECK(iconpicture::cropped(read).size == 20);
   CHECK(iconpicture::fromGreys(std::vector<std::uint8_t>(7)).size == 0);
}

TEST_CASE(aTileHasAClearBackgroundALineAndTheStylesColours)
{
   const auto styles = iconpicture::readStyles(embeddedText("resources/icons/styles.json"));
   CHECK(styles.size() == 4);
   const auto coverage = iconpicture::cover(square(40, 10, 30), 64);
   for (const auto& style : styles)
   {
      const auto pixels = iconpicture::paint(coverage, style);
      const auto shows = [&](int x, int y, const glm::vec3& colour)
      {
         const auto* pixel = &pixels.rgba[static_cast<std::size_t>(y * pixels.width + x) * 4];
         return (pixel[3] == 255) && (glm::vec3(pixel[0], pixel[1], pixel[2]) == colour);
      };
      CHECK(pixels.rgba[3] == 0);
      CHECK(shows(25, 32, style.colour[0]));
      CHECK(shows(40, 32, style.colour[2]));
      CHECK(shows(16, 32, style.line));
   }
}

TEST_CASE(aPartsTileKeyFollowsItsShapeAndNotItsNames)
{
   NodeLibrary library;
   library.loadEmbedded();
   Scene scene;
   auto group = scene.makeGroup("Lamp", *library.find("union"));
   group.children.push_back(scene.makeShape(*library.find("box"), *library.find("union")));
   const auto key = tilesubject::forPart("my_part-lamp_1", group, library).key;
   auto renamed = group;
   renamed.name = "Torch";
   renamed.children[0].name = "Foot";
   CHECK(tilesubject::forPart("my_part-lamp_1", renamed, library).key == key);
   auto turned = group;
   turned.transform.rotation_degrees.x = 90.0f;
   CHECK(tilesubject::forPart("my_part-lamp_1", turned, library).key != key);
}
