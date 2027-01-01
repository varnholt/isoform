#include "editor/settings.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>

#include "core/filepaths.h"
#include "core/matcaps.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

#ifdef __EMSCRIPTEN__
// The page's file system is lost on every reload, so the browser build keeps the settings in local storage too.
// clang-format off
EM_JS(char*, readStoredSettings, (), {
   const text = localStorage.getItem('isoform.settings');
   return text ? stringToNewUTF8(text) : 0;
});
EM_JS(void, storeSettings, (const char* text), {
   try {
      localStorage.setItem('isoform.settings', UTF8ToString(text));
   } catch (error) {
      // storage full or blocked: only the preferences are lost
   }
});
// clang-format on
#endif

namespace
{
constexpr std::size_t max_recent_files = 10;

const char* unitName(DisplayUnit unit)
{
   return unitSuffix(unit);
}

DisplayUnit unitFromName(const std::string& name)
{
   for (const DisplayUnit unit : {DisplayUnit::Millimetre, DisplayUnit::Centimetre, DisplayUnit::Metre, DisplayUnit::Inch})
   {
      if (name == unitName(unit))
      {
         return unit;
      }
   }
   return DisplayUnit::Millimetre;
}

std::optional<std::string> readSettingsText(const std::filesystem::path& path)
{
   if (std::ifstream file(path); file)
   {
      std::stringstream text;
      text << file.rdbuf();
      return text.str();
   }
#ifdef __EMSCRIPTEN__
   if (char* stored = readStoredSettings())
   {
      std::string text = stored;
      std::free(stored);
      return text;
   }
#endif
   return std::nullopt;
}

void writeSettingsText(const std::filesystem::path& path, const std::string& text)
{
   std::ofstream file(path);
   file << text;
#ifdef __EMSCRIPTEN__
   storeSettings(text.c_str());
#endif
}

Appearance appearanceFromJson(const nlohmann::json& json)
{
   Appearance appearance;
   appearance.theme = themeModeFromName(json.value("theme", std::string())).value_or(appearance.theme);
   appearance.interface_scale = nearestInterfaceScale(json.value("interface_scale", appearance.interface_scale));
   appearance.accent = accentColorFromName(json.value("accent_color", std::string())).value_or(appearance.accent);
   appearance.icons = iconStyleFromName(json.value("icon_style", std::string())).value_or(appearance.icons);
   return appearance;
}
}  // namespace

void Settings::addRecentFile(const std::filesystem::path& path)
{
   std::erase(recent_files, path);
   recent_files.insert(recent_files.begin(), path);
   if (recent_files.size() > max_recent_files)
   {
      recent_files.resize(max_recent_files);
   }
}

void Settings::load(const std::filesystem::path& path)
{
   const std::optional<std::string> text = readSettingsText(path);
   if (!text)
   {
      return;
   }
   const nlohmann::json json = nlohmann::json::parse(*text, nullptr, false);
   if (!json.is_object())
   {
      return;
   }
   display_unit = unitFromName(json.value("display_unit", std::string(unitName(display_unit))));
   snap_enabled = json.value("snap_enabled", snap_enabled);
   grid_snap_mm = json.value("grid_snap_mm", grid_snap_mm);
   angle_snap_degrees = json.value("angle_snap_degrees", angle_snap_degrees);
   surface_snap = json.value("surface_snap", surface_snap);
   gizmo_local = json.value("gizmo_local", gizmo_local);
   view_count = json.value("view_count", 1);
   if (view_count != 2 && view_count != 4)
   {
      view_count = 1;
   }
   left_collapsed = json.value("left_collapsed", left_collapsed);
   right_collapsed = json.value("right_collapsed", right_collapsed);
   show_timeline = json.value("show_timeline", show_timeline);
   show_grid = json.value("show_grid", show_grid);
   show_camera_guides = json.value("show_camera_guides", show_camera_guides);
   camera_guides = cameraguides::linesFromText(json.value("camera_guide_lines", std::string("golden"))).value_or(camera_guides);
   camera_guides.size_reference =
      cameraguides::sizeReferenceFromName(json.value("size_reference", std::string())).value_or(camera_guides.size_reference);
   placement_corner = cameraguides::cornerFromName(json.value("placement_corner", std::string())).value_or(placement_corner);
   placement_horizon = cameraguides::horizonFromName(json.value("placement_horizon", std::string())).value_or(placement_horizon);
   draft_shading = json.value("draft_shading", draft_shading);
   matcap_display = json.value("matcap_display", matcap_display);
   matcap = json.value("matcap", matcap);
   matcap = isMatcap(matcap) ? matcap : std::string(matcaps().front().name);
   matcap_tint = json.value("matcap_tint", matcap_tint);
   tile_size = std::clamp(json.value("tile_size", tile_size), smallest_tile, largest_tile);
   part_picture_size = std::clamp(json.value("part_picture_size", part_picture_size), smallest_part_picture, largest_part_picture);
   cost_display = json.value("cost_display", cost_display);
   surface_check_display = json.value("surface_check_display", surface_check_display);
   surface_check_mm = std::max(json.value("surface_check_mm", surface_check_mm), 0.0f);
   draft_while_dragging = json.value("draft_while_dragging", draft_while_dragging);
   print_checks = json.value("print_checks", print_checks);
   print_min_wall_mm = json.value("print_min_wall_mm", print_min_wall_mm);
   print_overhang_degrees = json.value("print_overhang_degrees", print_overhang_degrees);
   grid_spacing_mm = json.value("grid_spacing_mm", grid_spacing_mm);
   appearance = appearanceFromJson(json);
   window_width = json.value("window_width", window_width);
   window_height = json.value("window_height", window_height);
   window_maximized = json.value("window_maximized", window_maximized);
   for (const auto& [name, list] : {std::pair{"favourite_parts", &favourite_parts}, {"recent_parts", &recent_parts}})
   {
      list->clear();
      for (const auto& entry : json.value(name, nlohmann::json::array()))
      {
         if (entry.is_string())
         {
            list->push_back(entry.get<std::string>());
         }
      }
   }
   recent_files.clear();
   if (json.contains("recent_files") && json["recent_files"].is_array())
   {
      for (const auto& entry : json["recent_files"])
      {
         if (entry.is_string())
         {
            recent_files.push_back(pathFromUtf8(entry.get<std::string>()));
         }
      }
   }
}

void Settings::save(const std::filesystem::path& path) const
{
   nlohmann::json json;
   json["display_unit"] = unitName(display_unit);
   json["snap_enabled"] = snap_enabled;
   json["grid_snap_mm"] = grid_snap_mm;
   json["angle_snap_degrees"] = angle_snap_degrees;
   json["surface_snap"] = surface_snap;
   json["gizmo_local"] = gizmo_local;
   json["view_count"] = view_count;
   json["left_collapsed"] = left_collapsed;
   json["right_collapsed"] = right_collapsed;
   json["show_timeline"] = show_timeline;
   json["show_grid"] = show_grid;
   json["show_camera_guides"] = show_camera_guides;
   json["camera_guide_lines"] = cameraguides::linesToText(camera_guides);
   json["size_reference"] = cameraguides::sizeReferenceName(camera_guides.size_reference);
   json["placement_corner"] = cameraguides::cornerName(placement_corner);
   json["placement_horizon"] = cameraguides::horizonName(placement_horizon);
   json["draft_shading"] = draft_shading;
   json["matcap_display"] = matcap_display;
   json["matcap"] = matcap;
   json["matcap_tint"] = matcap_tint;
   json["tile_size"] = tile_size;
   json["part_picture_size"] = part_picture_size;
   json["cost_display"] = cost_display;
   json["surface_check_display"] = surface_check_display;
   json["surface_check_mm"] = surface_check_mm;
   json["draft_while_dragging"] = draft_while_dragging;
   json["print_checks"] = print_checks;
   json["print_min_wall_mm"] = print_min_wall_mm;
   json["print_overhang_degrees"] = print_overhang_degrees;
   json["grid_spacing_mm"] = grid_spacing_mm;
   json["theme"] = themeModeName(appearance.theme);
   json["interface_scale"] = appearance.interface_scale;
   json["accent_color"] = accentColorName(appearance.accent);
   json["icon_style"] = iconStyleName(appearance.icons);
   json["window_width"] = window_width;
   json["window_height"] = window_height;
   json["window_maximized"] = window_maximized;
   json["favourite_parts"] = favourite_parts;
   json["recent_parts"] = recent_parts;
   json["recent_files"] = nlohmann::json::array();
   for (const auto& recent : recent_files)
   {
      json["recent_files"].push_back(pathToUtf8(recent));
   }
   writeSettingsText(path, json.dump(3) + '\n');
}

std::filesystem::path settingsFolder()
{
#ifdef __APPLE__
   if (const char* home = std::getenv("HOME"); (home != nullptr) && (*home != '\0'))
   {
      const auto folder = std::filesystem::path(home) / "Library" / "Application Support" / "Isoform";
      std::error_code error;
      std::filesystem::create_directories(folder, error);
      if (!error)
      {
         return folder;
      }
   }
#endif
   return programFolder();
}
