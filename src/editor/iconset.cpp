#include "editor/iconset.h"

#include <IconsFontAwesome6.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "gpu/image.h"

extern const unsigned char iconsPorcelain[];
extern const std::size_t iconsPorcelain_size;
extern const unsigned char iconsMelt[];
extern const std::size_t iconsMelt_size;
extern const unsigned char iconsClay[];
extern const std::size_t iconsClay_size;
extern const unsigned char iconsPearl[];
extern const std::size_t iconsPearl_size;
extern const unsigned char iconsLayout[];
extern const std::size_t iconsLayout_size;

namespace
{
// characters that Font Awesome leaves free, for the icons it has no glyph of its own for
constexpr ImWchar first_own_character = 0xe700;

struct OwnIcon
{
   std::string_view name;
   std::string_view picture;  //!< its scene in resources/icons
   const char* plain;         //!< the Font Awesome glyph of the style "Plain"
};

constexpr auto shapes = std::to_array<OwnIcon>({
   {"box", "box", ICON_FA_CUBE},
   {"cone", "cone", ICON_FA_CARET_UP},
   {"sphere", "sphere", ICON_FA_CIRCLE},
   {"cylinder", "cylinder", ICON_FA_DATABASE},
   {"tube", "tube", ICON_FA_RING},
   {"torus", "torus", ICON_FA_LIFE_RING},
   {"pyramid", "pyramid", ICON_FA_MOUND},
   {"octahedron", "octahedron", ICON_FA_DIAMOND},
   {"chamfer_box", "chamfer_box", ICON_FA_BOX},
   {"chamfer_cyl", "chamfer_cyl", ICON_FA_DRUM},
   {"oil_tank", "oil_tank", ICON_FA_CAPSULES},
   {"capsule", "capsule", ICON_FA_PILLS},
   {"spindle", "spindle", ICON_FA_GEM},
   {"l_ext", "l_ext", ICON_FA_RULER_COMBINED},
   {"gengon", "gengon", ICON_FA_HEXAGON_NODES},
   {"c_ext", "c_ext", ICON_FA_MAGNET},
   {"ellipsoid", "ellipsoid", ICON_FA_EGG},
   {"half_space", "half_space", ICON_FA_SCISSORS},
   {"link", "link", ICON_FA_LINK},
   {"arc", "arc", ICON_FA_CIRCLE_NOTCH},
   {"outline", "outline", ICON_FA_DRAW_POLYGON},
   {"text", "text", ICON_FA_FONT},
   {"skeleton", "skeleton", ICON_FA_CIRCLE_NODES},
   {"bolt", "bolt", ICON_FA_SCREWDRIVER},
   {"hex_nut", "hex_nut", ICON_FA_CIRCLE_DOT},
   {"spring", "spring", ICON_FA_TORNADO},
   {"spur_gear", "spur_gear", ICON_FA_GEAR},
   {"enclosure", "enclosure", ICON_FA_BOX_OPEN},
   {"steam_deck", "gamepad", ICON_FA_GAMEPAD},  // the assembly (core/assemblies.h)
});

// The names a node file may give with @icon; the README lists them.
constexpr auto modifiers = std::to_array<OwnIcon>({
   {"bend", "modifier_bend", ICON_FA_ARROW_TURN_UP},
   {"twist", "modifier_twist", ICON_FA_TORNADO},
   {"taper", "modifier_taper", ICON_FA_FILTER},
   {"stretch", "modifier_stretch", ICON_FA_ARROWS_LEFT_RIGHT_TO_LINE},
   {"mirror", "modifier_mirror", ICON_FA_RIGHT_LEFT},
   {"grid_array", "modifier_grid_array", ICON_FA_GRIP},
   {"circular_array", "modifier_circular_array", ICON_FA_SPINNER},
   {"radial", "modifier_radial", ICON_FA_FAN},
   {"extrude", "modifier_extrude", ICON_FA_ARROW_UP_FROM_BRACKET},
   {"revolve", "modifier_revolve", ICON_FA_ARROWS_SPIN},
   {"helix", "modifier_helix", ICON_FA_DNA},
   {"spiral", "modifier_spiral", ICON_FA_HURRICANE},
   {"inflate", "modifier_inflate", ICON_FA_CLOUD},
   {"ripple", "modifier_ripple", ICON_FA_WATER},
   {"noise", "modifier_noise", ICON_FA_BRAILLE},
   {"broken_faces", "modifier_broken_faces", ICON_FA_GEM},
   {"rock_layers", "modifier_rock_layers", ICON_FA_LAYER_GROUP},
   {"rock_cracks", "modifier_rock_cracks", ICON_FA_BOLT},
   {"weathered_pits", "modifier_weathered_pits", ICON_FA_COOKIE},
   {"limit_area", "modifier_limit_area", ICON_FA_CROP},
   {"shell", "modifier_shell", ICON_FA_BULLSEYE},
   {"slice", "modifier_slice", ICON_FA_SCISSORS},
   {"offset", "modifier_offset", ICON_FA_EXPAND},
   {"outline", "modifier_outline", ICON_FA_VECTOR_SQUARE},
   {"move", "move", ICON_FA_UP_DOWN_LEFT_RIGHT},
   {"surface_map", "surface_checker", ICON_FA_CHESS_BOARD},
});

constexpr auto categories = std::to_array<OwnIcon>({
   {"Standard Primitives", "box", ICON_FA_CUBE},
   {"Extended Primitives", "chamfer_box", ICON_FA_CUBES},
   {"More Shapes", "shapes", ICON_FA_SHAPES},
   {"Mechanical", "mechanical", ICON_FA_GEARS},
   {"Organic", "organic", ICON_FA_SEEDLING},
   {"Cutters", "cutters", ICON_FA_SCISSORS},
   {"Print helpers", "print", ICON_FA_PRINT},
   {"Lighting", "light", ICON_FA_LIGHTBULB},
   {"Showcase", "gamepad", ICON_FA_GAMEPAD},
});

// The picture shown for a Font Awesome glyph. The small marks of the interface (carets, plus, cross, dots) are left
// out: they stay plain in every style.
constexpr auto pictures = std::to_array<std::pair<const char*, std::string_view>>({
   {ICON_FA_ANCHOR, "ground"},
   {ICON_FA_ARROWS_DOWN_TO_LINE, "drop_to_ground"},
   {ICON_FA_ARROWS_LEFT_RIGHT_TO_LINE, "modifier_stretch"},
   {ICON_FA_ARROWS_ROTATE, "rotate"},
   {ICON_FA_ARROW_DOWN, "down"},
   {ICON_FA_ARROW_POINTER, "select"},
   {ICON_FA_ARROW_ROTATE_LEFT, "undo"},
   {ICON_FA_ARROW_ROTATE_RIGHT, "redo"},
   {ICON_FA_ARROW_UP, "up"},
   {ICON_FA_BACKWARD_STEP, "previous"},
   {ICON_FA_BAN, "select_none"},
   {ICON_FA_BEZIER_CURVE, "curve"},
   {ICON_FA_BOOK, "manual"},
   {ICON_FA_BOOK_OPEN, "examples"},
   {ICON_FA_BORDER_ALL, "four_views"},
   {ICON_FA_BOXES_STACKED, "print_plates"},
   {ICON_FA_BULLSEYE, "target"},
   {ICON_FA_CAMERA, "camera"},
   {ICON_FA_CHECK_DOUBLE, "select_all"},
   {ICON_FA_CHESS_BOARD, "surface_checker"},
   {ICON_FA_CIRCLE_DOT, "target"},
   {ICON_FA_CIRCLE_EXCLAMATION, "error"},
   {ICON_FA_CIRCLE_HALF_STROKE, "shading"},
   {ICON_FA_CIRCLE_INFO, "info"},
   {ICON_FA_CIRCLE_NODES, "nodes"},
   {ICON_FA_CLOCK, "animate"},
   {ICON_FA_CLOCK_ROTATE_LEFT, "recent"},
   {ICON_FA_CLONE, "duplicate"},
   {ICON_FA_CLOUD_SUN, "sky"},
   {ICON_FA_CODE, "code"},
   {ICON_FA_CODE_BRANCH, "variants"},
   {ICON_FA_COPY, "duplicate"},
   {ICON_FA_CROSSHAIRS, "frame_selected"},
   {ICON_FA_CUBE, "box"},
   {ICON_FA_CUBES_STACKED, "parts"},
   {ICON_FA_DOWNLOAD, "import"},
   {ICON_FA_DRAW_POLYGON, "draw_outline"},
   {ICON_FA_ERASER, "erase"},
   {ICON_FA_EXPAND, "frame"},
   {ICON_FA_EYE, "eye"},
   {ICON_FA_EYE_SLASH, "hidden"},
   {ICON_FA_FEATHER, "draft"},
   {ICON_FA_FEATHER_POINTED, "draft"},
   {ICON_FA_FILE, "new"},
   {ICON_FA_FILE_EXPORT, "export"},
   {ICON_FA_FILE_LINES, "scene_file"},
   {ICON_FA_FILE_PEN, "save_as"},
   {ICON_FA_FIRE, "render_cost"},
   {ICON_FA_FLOPPY_DISK, "save"},
   {ICON_FA_FOLDER, "folder"},
   {ICON_FA_FOLDER_OPEN, "open"},
   {ICON_FA_FOLDER_PLUS, "new_folder"},
   {ICON_FA_FORWARD_STEP, "next"},
   {ICON_FA_GAMEPAD, "gamepad"},
   {ICON_FA_GEARS, "mechanical"},
   {ICON_FA_GLOBE, "world"},
   {ICON_FA_GRADUATION_CAP, "first_steps"},
   {ICON_FA_HAND_DOTS, "sculpt"},
   {ICON_FA_IMAGE, "image"},
   {ICON_FA_KEY, "key"},
   {ICON_FA_KEYBOARD, "shortcuts"},
   {ICON_FA_LAYER_GROUP, "layers"},
   {ICON_FA_LIGHTBULB, "light"},
   {ICON_FA_LIST, "list"},
   {ICON_FA_MAGNET, "snap"},
   {ICON_FA_MAGNIFYING_GLASS, "find"},
   {ICON_FA_MAXIMIZE, "maximize"},
   {ICON_FA_MINIMIZE, "minimize"},
   {ICON_FA_MOON, "moon"},
   {ICON_FA_OBJECT_GROUP, "group"},
   {ICON_FA_OBJECT_UNGROUP, "ungroup"},
   {ICON_FA_PALETTE, "materials"},
   {ICON_FA_PAUSE, "pause"},
   {ICON_FA_PEN, "edit"},
   {ICON_FA_PEN_RULER, "edit"},
   {ICON_FA_PERSON, "person"},
   {ICON_FA_PERSON_WALKING, "person"},
   {ICON_FA_PLAY, "play"},
   {ICON_FA_PLUG, "plugin"},
   {ICON_FA_PRINT, "print"},
   {ICON_FA_PUZZLE_PIECE, "extension"},
   {ICON_FA_RIGHT_FROM_BRACKET, "exit"},
   {ICON_FA_RIGHT_LEFT, "invert_selection"},
   {ICON_FA_ROTATE, "rotate"},
   {ICON_FA_ROTATE_LEFT, "undo"},
   {ICON_FA_ROTATE_RIGHT, "redo"},
   {ICON_FA_RULER, "measure"},
   {ICON_FA_RULER_HORIZONTAL, "units"},
   {ICON_FA_SCISSORS, "cutters"},
   {ICON_FA_SCREWDRIVER_WRENCH, "tools"},
   {ICON_FA_SEEDLING, "organic"},
   {ICON_FA_SHAPES, "shapes"},
   {ICON_FA_SLIDERS, "properties"},
   {ICON_FA_SQUARE_CARET_DOWN, "view_bottom"},
   {ICON_FA_SQUARE_CARET_LEFT, "view_left"},
   {ICON_FA_SQUARE_CARET_UP, "view_top"},
   {ICON_FA_SQUARE_FULL, "view_front"},
   {ICON_FA_STAR, "favourite"},
   {ICON_FA_SUN, "sun"},
   {ICON_FA_TABLE_CELLS, "grid"},
   {ICON_FA_TABLE_CELLS_LARGE, "four_views"},
   {ICON_FA_TABLE_COLUMNS, "two_views"},
   {ICON_FA_TEXT_HEIGHT, "interface_size"},
   {ICON_FA_TRASH, "delete"},
   {ICON_FA_TRASH_CAN, "delete"},
   {ICON_FA_TRIANGLE_EXCLAMATION, "warning"},
   {ICON_FA_UP_DOWN_LEFT_RIGHT, "move"},
   {ICON_FA_UP_RIGHT_AND_DOWN_LEFT_FROM_CENTER, "scale"},
   {ICON_FA_VECTOR_SQUARE, "retopology"},
   {ICON_FA_WAND_MAGIC_SPARKLES, "creator"},
   {ICON_FA_WATER, "water"},
   {ICON_FA_WEIGHT_HANGING, "weight"},
   {ICON_FA_WINDOW_MAXIMIZE, "single_view"},
   {ICON_FA_WINDOW_RESTORE, "restore_layout"},
});

ImWchar characterOf(const char* text)
{
   unsigned int character = 0;
   ImTextCharFromUtf8(&character, text, nullptr);
   return static_cast<ImWchar>(character);
}

struct Character
{
   ImWchar character = 0;
   std::string text;
   const OwnIcon* icon = nullptr;
};

// the icons of all three tables with the character each got
const std::vector<Character>& ownCharacters()
{
   static const std::vector<Character> characters = []
   {
      std::vector<Character> result;
      const auto add = [&result](std::span<const OwnIcon> icons)
      {
         for (const OwnIcon& icon : icons)
         {
            const auto character = static_cast<ImWchar>(first_own_character + result.size());
            char text[5] = {};
            ImTextCharToUtf8(text, character);
            result.push_back({character, text, &icon});
         }
      };
      add(shapes);
      add(modifiers);
      add(categories);
      return result;
   }();
   return characters;
}

const char* find(std::span<const OwnIcon> table, std::size_t offset, std::string_view name)
{
   const auto it = std::ranges::find(table, name, &OwnIcon::name);
   return (it != table.end()) ? ownCharacters()[offset + static_cast<std::size_t>(it - table.begin())].text.c_str() : nullptr;
}

struct Region
{
   int x = 0;
   int y = 0;
};

/// \brief all icons of a style in all sizes, as make_icons (src/icons) arranged them.
class Sheet
{
public:
   explicit Sheet(IconStyle style)
   {
      const auto [data, size] = file(style);
      _pixels = decodePixels(std::string(reinterpret_cast<const char*>(data), size));
      const auto layout = nlohmann::json::parse(iconsLayout, iconsLayout + iconsLayout_size);
      _sizes = layout.at("sizes").get<std::vector<int>>();
      for (const auto& name : layout.at("names"))
      {
         _index.emplace(name.get<std::string>(), static_cast<int>(_index.size()));
      }
   }

   bool isEmpty() const
   {
      return _pixels.rgba.empty() || _sizes.empty();
   }

   /// \brief returns the largest size that fits, since icons are drawn pixel by pixel for the sizes they have.
   int sizeFor(float pixels) const
   {
      int best = _sizes.front();
      for (const int size : _sizes)
      {
         if (static_cast<float>(size) <= pixels + 0.5f)
         {
            best = size;
         }
      }
      return best;
   }

   std::optional<Region> find(std::string_view picture, int wanted) const
   {
      const auto it = _index.find(picture);
      if (it == _index.end())
      {
         return std::nullopt;
      }
      int top = 0;
      for (const int size : _sizes)
      {
         const int columns = _pixels.width / size;
         if (size == wanted)
         {
            return Region{it->second % columns * size, top + it->second / columns * size};
         }
         top += (static_cast<int>(_index.size()) + columns - 1) / columns * size;
      }
      return std::nullopt;
   }

   void copy(const Region& from, int size, unsigned char* to, int to_width) const
   {
      for (int row = 0; row < size; ++row)
      {
         const auto* source = &_pixels.rgba[static_cast<std::size_t>((from.y + row) * _pixels.width + from.x) * 4];
         std::memcpy(to + static_cast<std::size_t>(row) * to_width * 4, source, static_cast<std::size_t>(size) * 4);
      }
   }

private:
   static std::pair<const unsigned char*, std::size_t> file(IconStyle style)
   {
      switch (style)
      {
         case IconStyle::Melt:
            return {iconsMelt, iconsMelt_size};
         case IconStyle::Clay:
            return {iconsClay, iconsClay_size};
         case IconStyle::Pearl:
            return {iconsPearl, iconsPearl_size};
         case IconStyle::Porcelain:
         case IconStyle::Plain:
            break;
      }
      return {iconsPorcelain, iconsPorcelain_size};
   }

   ImagePixels _pixels;
   std::vector<int> _sizes;
   std::map<std::string, int, std::less<>> _index;
};

void buildPlain(ImFontAtlas& atlas, std::span<const iconset::Target> targets)
{
   atlas.Build();
   for (const auto& target : targets)
   {
      for (const auto& own : ownCharacters())
      {
         target.font->AddRemapChar(own.character, characterOf(own.icon->plain));
      }
   }
}
}  // namespace

const char* iconset::shape(std::string_view type_id)
{
   return find(shapes, 0, type_id);
}

const char* iconset::modifier(std::string_view icon_name)
{
   return find(modifiers, shapes.size(), icon_name);
}

const char* iconset::category(std::string_view name)
{
   return find(categories, shapes.size() + modifiers.size(), name);
}

void iconset::build(ImFontAtlas& atlas, IconStyle style, std::span<const Target> targets, float scale)
{
   if (style == IconStyle::Plain)
   {
      buildPlain(atlas, targets);
      return;
   }
   const Sheet sheet(style);
   if (sheet.isEmpty())
   {
      buildPlain(atlas, targets);
      return;
   }

   std::vector<std::pair<ImWchar, std::string_view>> wanted;
   for (const auto& [glyph, picture] : pictures)
   {
      wanted.emplace_back(characterOf(glyph), picture);
   }
   for (const auto& own : ownCharacters())
   {
      wanted.emplace_back(own.character, own.icon->picture);
   }

   // fonts that want the same size share one copy in the atlas
   std::map<std::pair<std::string_view, int>, int> places;
   for (const auto& target : targets)
   {
      const int size = sheet.sizeFor(target.pixels);
      for (const auto& [character, picture] : wanted)
      {
         if (sheet.find(picture, size).has_value() && !places.contains({picture, size}))
         {
            places[{picture, size}] = atlas.AddCustomRectRegular(size, size);
         }
      }
   }
   atlas.Build();

   unsigned char* pixels = nullptr;
   int width = 0;
   int height = 0;
   atlas.GetTexDataAsRGBA32(&pixels, &width, &height);
   for (const auto& [key, index] : places)
   {
      const ImFontAtlasCustomRect* rect = atlas.GetCustomRectByIndex(index);
      sheet.copy(*sheet.find(key.first, key.second), key.second, pixels + (static_cast<std::size_t>(rect->Y) * width + rect->X) * 4, width);
   }

   for (const auto& target : targets)
   {
      const int size = sheet.sizeFor(target.pixels);
      const auto side = static_cast<float>(size);
      const float top = std::round((target.font->FontSize - side) * 0.5f);
      const float advance = side + std::round(scale);
      for (const auto& [character, picture] : wanted)
      {
         const auto place = places.find({picture, size});
         if (place == places.end())
         {
            continue;
         }
         ImVec2 uv_min;
         ImVec2 uv_max;
         atlas.CalcCustomRectUV(atlas.GetCustomRectByIndex(place->second), &uv_min, &uv_max);
         target.font->AddGlyph(nullptr, character, 0.0f, top, side, top + side, uv_min.x, uv_min.y, uv_max.x, uv_max.y, advance);
         target.font->Glyphs.back().Colored = 1;
      }
      // AddGlyph may have moved the glyphs, and a font without a space would look this one up while it is rebuilt
      target.font->FallbackGlyph = nullptr;
      // the last glyph of a character counts, so these replace Font Awesome's
      target.font->BuildLookupTable();
   }
}
