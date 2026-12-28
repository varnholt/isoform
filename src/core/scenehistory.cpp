#include "core/scenehistory.h"

namespace scenehistory
{
namespace fs = std::filesystem;

fs::path folder(const fs::path& scene)
{
   return scene.parent_path() / ".isoform-history";
}

fs::path versionPath(const fs::path& scene, int version)
{
   return folder(scene) / (scene.filename().string() + "." + std::to_string(version));
}

fs::path undonePath(const fs::path& scene)
{
   return folder(scene) / (scene.filename().string() + ".undone");
}

std::string keep(const fs::path& scene)
{
   std::error_code error;
   if (!fs::is_regular_file(scene, error))
   {
      return {};
   }
   fs::create_directories(folder(scene), error);
   if (error)
   {
      return "could not make " + folder(scene).string() + ": " + error.message();
   }
   fs::remove(versionPath(scene, max_versions), error);
   for (int version = max_versions - 1; version >= 1; --version)
   {
      if (fs::exists(versionPath(scene, version), error))
      {
         fs::rename(versionPath(scene, version), versionPath(scene, version + 1), error);
         if (error)
         {
            return "could not move " + versionPath(scene, version).string() + ": " + error.message();
         }
      }
   }
   fs::copy_file(scene, versionPath(scene, 1), fs::copy_options::overwrite_existing, error);
   return error ? ("could not keep a copy of " + scene.string() + ": " + error.message()) : std::string();
}

std::vector<Version> versions(const fs::path& scene)
{
   std::vector<Version> result;
   std::error_code error;
   for (int version = 1; version <= max_versions; ++version)
   {
      const auto path = versionPath(scene, version);
      if (fs::is_regular_file(path, error))
      {
         result.push_back({version, path, fs::last_write_time(path, error)});
      }
   }
   return result;
}

std::string undo(const fs::path& scene, int steps)
{
   if ((steps < 1) || (steps > max_versions))
   {
      return "steps must be 1 to " + std::to_string(max_versions);
   }
   std::error_code error;
   const auto restored = versionPath(scene, steps);
   if (!fs::is_regular_file(restored, error))
   {
      const auto kept = versions(scene).size();
      return "there " + std::string((kept == 1) ? "is " : "are ") + std::to_string(kept) + " earlier version" + ((kept == 1) ? "" : "s") +
             " of " + scene.filename().string() + ", not " + std::to_string(steps);
   }
   if (fs::is_regular_file(scene, error))
   {
      fs::copy_file(scene, undonePath(scene), fs::copy_options::overwrite_existing, error);
      if (error)
      {
         return "could not keep the current scene: " + error.message();
      }
   }
   fs::copy_file(restored, scene, fs::copy_options::overwrite_existing, error);
   if (error)
   {
      return "could not restore " + restored.string() + ": " + error.message();
   }
   // the restored version and the newer ones are used up; the older ones move up
   for (int version = 1; version <= max_versions; ++version)
   {
      const auto from = version + steps;
      fs::remove(versionPath(scene, version), error);
      if ((from <= max_versions) && fs::exists(versionPath(scene, from), error))
      {
         fs::rename(versionPath(scene, from), versionPath(scene, version), error);
      }
   }
   return {};
}
}  // namespace scenehistory
