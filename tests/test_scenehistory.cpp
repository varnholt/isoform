#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "check.h"
#include "core/scenehistory.h"

namespace
{
namespace fs = std::filesystem;

void write(const fs::path& path, const std::string& text)
{
   std::ofstream(path, std::ios::binary) << text;
}

std::string read(const fs::path& path)
{
   std::ifstream file(path, std::ios::binary);
   std::ostringstream text;
   text << file.rdbuf();
   return text.str();
}

// a scene saved by a tool: the old file is kept first, as the command line tools do
void save(const fs::path& path, const std::string& text)
{
   CHECK(scenehistory::keep(path).empty());
   write(path, text);
}

fs::path freshFolder(const char* name)
{
   const auto folder = fs::temp_directory_path() / name;
   fs::remove_all(folder);
   fs::create_directories(folder);
   return folder;
}
}  // namespace

TEST_CASE(scene_history_takes_back_tool_changes_one_by_one)
{
   const auto scene = freshFolder("isoform_history_steps") / "crate.isoform";
   save(scene, "first");
   CHECK(scenehistory::versions(scene).empty());  // nothing was overwritten yet
   save(scene, "second");
   save(scene, "third");
   CHECK(scenehistory::versions(scene).size() == 2);

   CHECK(scenehistory::undo(scene).empty());
   CHECK(read(scene) == "second");
   CHECK(read(scenehistory::undonePath(scene)) == "third");
   CHECK(scenehistory::undo(scene).empty());
   CHECK(read(scene) == "first");
   CHECK(!scenehistory::undo(scene).empty());  // nothing older left
   CHECK(read(scene) == "first");
}

TEST_CASE(scene_history_goes_back_several_steps_at_once)
{
   const auto scene = freshFolder("isoform_history_jump") / "radio.isoform";
   for (const auto* text : {"a", "b", "c", "d"})
   {
      save(scene, text);
   }
   CHECK(scenehistory::undo(scene, 2).empty());
   CHECK(read(scene) == "b");
   CHECK(scenehistory::undo(scene).empty());
   CHECK(read(scene) == "a");
}

TEST_CASE(scene_history_keeps_only_the_newest_versions)
{
   const auto scene = freshFolder("isoform_history_limit") / "monster.isoform";
   for (int i = 0; i <= scenehistory::max_versions + 3; ++i)
   {
      save(scene, std::to_string(i));
   }
   const auto kept = scenehistory::versions(scene);
   CHECK(static_cast<int>(kept.size()) == scenehistory::max_versions);
   CHECK(read(kept.front().path) == std::to_string(scenehistory::max_versions + 2));
   CHECK(read(kept.back().path) == "3");
}

TEST_CASE(scene_history_keeps_other_scenes_apart)
{
   const auto folder = freshFolder("isoform_history_apart");
   save(folder / "a.isoform", "a1");
   save(folder / "b.isoform", "b1");
   save(folder / "a.isoform", "a2");
   CHECK(scenehistory::versions(folder / "b.isoform").empty());
   CHECK(scenehistory::undo(folder / "a.isoform").empty());
   CHECK(read(folder / "a.isoform") == "a1");
   CHECK(read(folder / "b.isoform") == "b1");
}
