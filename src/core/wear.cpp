#include "core/wear.h"

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

namespace
{
constexpr auto plain_look = "basic";
constexpr auto rubbed_look = "";  // the shape's own material, rubbed matt; see rubbedLook()

struct NamedValue
{
   const char* name;
   glm::vec3 value;
};

struct LayerRecipe
{
   const char* mask;
   const char* look;
   float amount;
   float size_share;                       // pattern size as a share of the shape's longest side
   float width_share = 0.0f;               // line width as a share of the pattern size, for masks that draw lines
   std::vector<NamedValue> look_values{};  // where the look differs from its defaults
   std::vector<NamedValue> mask_values{};
   float opacity = 1.0f;
};

struct Recipe
{
   WearKind kind;
   std::vector<LayerRecipe> layers;
};

const std::vector<Recipe>& recipes()
{
   static const std::vector<NamedValue> steel = {{"color", {0.55f, 0.54f, 0.52f}}, {"roughness", glm::vec3(0.42f)}};
   static const std::vector<NamedValue> earth = {{"color", {0.17f, 0.135f, 0.095f}}};
   static const std::vector<NamedValue> rubbed = {{"softness", glm::vec3(0.8f)}};
   constexpr auto thin = 0.65f;  // rubbing and dirt let the material below show through
   static const std::vector<NamedValue> crisp = {{"softness", glm::vec3(0.1f)}};
   static const std::vector<Recipe> all = {
      {{"worn_edges",
        "Worn edges",
        "Outer edges rubbed matt: dark materials turn paler, light ones darker. For wood, stone, ceramic and plastic.",
        false},
       {{"worn_edges", rubbed_look, 0.5f, 0.025f, 0.0f, {}, rubbed, thin}}},
      {{"worn_edges_metal", "Worn edges, bare metal", "Paint knocked off the outer edges down to the metal.", false},
       {{"worn_edges", "metal", 0.5f, 0.025f, 0.0f, steel}}},
      {{"worn_patches", "Worn patches", "Patches where the surface is rubbed matt: dark materials turn paler, light ones darker.", false},
       {{"worn_patches", rubbed_look, 0.25f, 0.18f, 0.0f, {}, rubbed, thin}}},
      {{"worn_patches_metal", "Worn patches, bare metal", "Paint flaked off in patches down to the metal.", false},
       {{"worn_patches", "metal", 0.15f, 0.18f, 0.0f, steel}}},
      {{"scratches", "Scratches", "Matt scratches in every direction.", false}, {{"scratches", rubbed_look, 0.4f, 0.18f, 0.016f}}},
      {{"scratches_metal", "Scratches, bare metal", "Scratches through the paint to the metal.", false},
       {{"scratches", "metal", 0.4f, 0.18f, 0.016f, steel}}},
      {{"grime", "Dirt in hollows", "Dirt in inner corners, grooves and holes, and around whatever stands on the shape.", false},
       {{"grime", "dirt", 0.45f, 0.06f, 0.0f, earth, {}, 0.8f}}},
      {{"streaks", "Dirt streaks", "Dark streaks that rain washed down steep faces.", false}, {{"streaks", "dirt", 0.5f, 0.35f, 0.05f}}},
      {{"rust_streaks", "Rust streaks", "Rusty water run down steep faces.", false}, {{"streaks", "rust", 0.5f, 0.35f, 0.05f}}},
      {{"dust", "Dust on top", "A thin, soft layer of dust on what faces up.", false}, {{"settled", "dust", 0.6f, 0.12f}}},
      {{"sand", "Sand on top", "Sand blown onto what faces up.", false}, {{"settled", "sand", 0.6f, 0.15f, 0.0f, {}, crisp}}},
      {{"snow", "Snow on top", "Fresh snow on what faces up.", false}, {{"settled", "snow", 0.75f, 0.2f, 0.0f, {}, crisp}}},
      {{"used", "Used", "Light wear: rubbed edges, a few scratches and some dirt in the hollows.", true},
       {{"scratches", rubbed_look, 0.25f, 0.18f, 0.012f},
        {"worn_edges", rubbed_look, 0.3f, 0.015f, 0.0f, {}, rubbed, 0.5f},
        {"grime", "dirt", 0.3f, 0.04f, 0.0f, earth, {}, thin}}},
      {{"used_metal", "Used, painted metal", "Light wear: paint off the edges, a few scratches and some dirt in the hollows.", true},
       {{"scratches", "metal", 0.25f, 0.18f, 0.012f, steel},
        {"worn_edges", "metal", 0.4f, 0.02f, 0.0f, steel},
        {"grime", "dirt", 0.3f, 0.04f, 0.0f, earth, {}, thin}}},
      {{"neglected", "Old and dirty", "Heavy wear: worn edges and patches, dirt in the hollows, streaks and dust.", true},
       {{"worn_patches", rubbed_look, 0.15f, 0.2f, 0.0f, {}, rubbed, thin},
        {"worn_edges", rubbed_look, 0.5f, 0.025f, 0.0f, {}, rubbed, thin},
        {"streaks", "dirt", 0.4f, 0.35f, 0.05f},
        {"grime", "dirt", 0.55f, 0.07f, 0.0f, earth, {}, 0.8f},
        {"settled", "dust", 0.45f, 0.12f}}},
      {{"neglected_metal", "Old and rusty, painted metal", "Heavy wear: paint gone from edges and patches, rust, dirt and dust.", true},
       {{"worn_patches", "rust", 0.12f, 0.2f},
        {"worn_edges", "metal", 0.55f, 0.03f, 0.0f, steel},
        {"streaks", "rust", 0.35f, 0.35f, 0.05f},
        {"grime", "dirt", 0.55f, 0.07f, 0.0f, earth, {}, 0.8f},
        {"settled", "dust", 0.45f, 0.12f}}},
   };
   return all;
}

void setValue(const NodeLibrary& library, NodeInstance& node, std::string_view name, const glm::vec3& value)
{
   const NodeType* type = library.find(node.type_id);
   const int index = (type != nullptr) ? type->parameterIndex(name) : -1;
   if (index >= 0)
   {
      const auto at = static_cast<std::size_t>(index);
      node.values[at] = clampToSpec(type->parameters[at], value);
   }
}

// the material as it looks where it is rubbed, without gloss: dark colours turn paler, light ones show the clay or wood below
NodeInstance rubbedLook(NodeInstance look, const NodeLibrary& library)
{
   constexpr auto pale = glm::vec3(0.75f);
   constexpr auto raw = glm::vec3(0.36f, 0.27f, 0.19f);
   constexpr auto light_from = 0.4f;
   const NodeType* type = library.find(look.type_id);
   for (std::size_t i = 0; (type != nullptr) && (i < type->parameters.size()); ++i)
   {
      const auto& parameter = type->parameters[i];
      if (parameter.unit == ParameterUnit::Color)
      {
         const auto brightness = glm::dot(look.values[i], glm::vec3(0.2126f, 0.7152f, 0.0722f));
         const auto faded = glm::mix(look.values[i], glm::vec3(brightness), 0.3f);
         look.values[i] = (brightness < light_from) ? glm::mix(faded, pale, 0.25f) : glm::mix(faded, raw, 0.75f);
      }
   }
   setValue(library, look, "roughness", glm::vec3(0.9f));
   setValue(library, look, "reflection", glm::vec3(0.0f));
   return look;
}
}  // namespace

std::span<const WearKind> wear::kinds()
{
   static const auto all = []
   {
      std::vector<WearKind> kinds;
      std::ranges::transform(recipes(), std::back_inserter(kinds), &Recipe::kind);
      return kinds;
   }();
   return all;
}

const WearKind* wear::findKind(std::string_view id)
{
   const auto all = kinds();
   const auto found = std::ranges::find_if(all, [&](const WearKind& kind) { return kind.id == id; });
   return (found != all.end()) ? &*found : nullptr;
}

std::size_t wear::add(SceneObject& object, const WearKind& kind, float shape_size, const WearOptions& options, const NodeLibrary& library)
{
   if (object.material.empty())
   {
      MaterialLayer base;
      base.setLook(*library.find(plain_look), library);
      object.material.push_back(std::move(base));
   }
   const auto first = object.material.size();
   const MaterialLayer base = object.material.front();
   const auto recipe =
      std::ranges::find_if(recipes(), [&](const Recipe& candidate) { return candidate.kind.id == std::string_view(kind.id); });
   auto seed = options.seed.value_or(1.0f);
   for (const auto& layer_recipe : recipe->layers)
   {
      MaterialLayer layer;
      if (layer_recipe.look == std::string_view(rubbed_look))
      {
         layer.look = rubbedLook(base.look, library);
         layer.space = base.space;
      }
      else
      {
         layer.setLook(*library.find(layer_recipe.look), library);
      }
      for (const auto& [name, value] : layer_recipe.look_values)
      {
         setValue(library, layer.look, name, value);
      }
      layer.mask = NodeInstance::fromType(*library.find(layer_recipe.mask));
      for (const auto& [name, value] : layer_recipe.mask_values)
      {
         setValue(library, layer.mask, name, value);
      }
      const auto size = kind.is_set ? (layer_recipe.size_share * shape_size) : options.size.value_or(layer_recipe.size_share * shape_size);
      const auto amount =
         kind.is_set ? (2.0f * options.amount.value_or(0.5f) * layer_recipe.amount) : options.amount.value_or(layer_recipe.amount);
      setValue(library, layer.mask, "size", glm::vec3(size));
      setValue(library, layer.mask, "amount", glm::vec3(amount));
      setValue(library, layer.mask, "seed", glm::vec3(seed));
      layer.amount = layer_recipe.opacity;
      if (layer_recipe.width_share > 0.0f)
      {
         setValue(library, layer.mask, "width", glm::vec3(layer_recipe.width_share * size));
      }
      if (options.unevenness)
      {
         setValue(library, layer.mask, "unevenness", glm::vec3(*options.unevenness));
      }
      seed += 1.0f;  // the layers of a set must not repeat each other's pattern
      object.material.push_back(std::move(layer));
   }
   return first;
}
