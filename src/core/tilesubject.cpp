#include "core/tilesubject.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <iterator>
#include <utility>

#include "core/assemblies.h"
#include "core/embeddedfiles.h"
#include "core/filepaths.h"
#include "core/partobject.h"
#include "core/partsearch.h"
#include "core/scenejson.h"
#include "core/shadergenerator.h"
#include "core/shadowbox.h"

namespace
{
constexpr int drawing_revision = 1;        // raise it when the way pictures are drawn changes, so all are drawn again
constexpr float profile_height_mm = 3.0f;  // a 2D profile is a thin plate

// shapes that are shown by their icon's scene
constexpr auto shapes_with_icon =
   std::to_array<const char*>({"box",        "cone",        "sphere",      "cylinder",   "tube",    "torus",   "pyramid",
                               "octahedron", "chamfer_box", "chamfer_cyl", "oil_tank",   "capsule", "spindle", "l_ext",
                               "gengon",     "c_ext",       "ellipsoid",   "half_space", "link",    "arc",     "outline",
                               "text",       "skeleton",    "spur_gear",   "enclosure"});

constexpr auto symbols = std::to_array<std::pair<const char*, const char*>>({
   {tilesubject::group, "symbols/group.isoform"},
   {tilesubject::sun, "symbols/sun.isoform"},
   {tilesubject::omni, "symbols/light.isoform"},
   {tilesubject::spot, "symbols/target.isoform"},
   {tilesubject::sky, "symbols/sky.isoform"},
   {"steam_deck", "symbols/gamepad.isoform"},
});

struct SampleValue
{
   const char* id;
   const char* parameter;
   float value;
};

// shapes that are too thin to recognise at their default size; only their picture uses these values
constexpr auto sample_values = std::to_array<SampleValue>({
   {"rope", "span", 52.0f},
   {"rope", "diameter", 15.0f},
   {"rope", "lay", 34.0f},
   {"chain", "links", 3.0f},
   {"chain", "wire", 3.4f},
   {"dial_marks", "divisions", 12.0f},
   {"dial_marks", "long_every", 3.0f},
   {"dial_marks", "mark_length", 13.0f},
   {"dial_marks", "mark_width", 5.0f},
   {"dial_marks", "long_length", 20.0f},
   {"dial_marks", "long_width", 9.0f},
   {"i_beam", "beam_length", 75.0f},
   {"i_beam", "web", 12.0f},
   {"i_beam", "flange", 14.0f},
   {"i_beam", "width", 80.0f},
});

/// \brief FNV-1a, 64 bit: the same on every start and every system.
class Hash
{
public:
   void add(std::string_view text)
   {
      for (const char c : text)
      {
         _value = (_value ^ static_cast<unsigned char>(c)) * 1099511628211ull;
      }
      _value = (_value ^ 0xff) * 1099511628211ull;  // "ab", "c" differs from "a", "bc"
   }

   void add(float number)
   {
      // rounded, so a last digit that one system computes differently does not matter
      char text[32];
      std::snprintf(text, sizeof(text), "%.4g", static_cast<double>((number == 0.0f) ? 0.0f : number));
      add(std::string_view(text));
   }

   void add(const glm::vec3& numbers)
   {
      add(numbers.x);
      add(numbers.y);
      add(numbers.z);
   }

   std::string text() const
   {
      char text[17];
      std::snprintf(text, sizeof(text), "%016llx", static_cast<unsigned long long>(_value));
      return text;
   }

private:
   std::uint64_t _value = 14695981039346656037ull;
};

void addNode(Hash& hash, const NodeInstance& node, const NodeLibrary& library)
{
   hash.add(node.type_id);
   if (const auto* type = library.find(node.type_id))
   {
      hash.add(type->code);
   }
   for (const auto& value : node.values)
   {
      hash.add(value);
   }
   for (const auto& point : node.points)
   {
      hash.add(point);
   }
   for (const auto& ball : node.balls)
   {
      hash.add(ball.position);
      hash.add(ball.radius);
      hash.add(static_cast<float>(ball.parent));
   }
   hash.add(node.text);
   for (const auto& pattern : node.pattern)
   {
      addNode(hash, pattern, library);
   }
}

void addObject(Hash& hash, const SceneObject& object, const NodeLibrary& library)
{
   if ((object.kind == SceneObject::Kind::Light) || !object.visible)
   {
      return;
   }
   if (object.volume != nullptr)
   {
      hash.add(object.volume->origin);
      hash.add(object.volume->cell_size);
      hash.add(glm::vec3(object.volume->size));
      for (const auto& brick : object.volume->bricks)
      {
         hash.add(std::string_view(reinterpret_cast<const char*>(brick->data()), sizeof(*brick)));
      }
   }
   hash.add(object.name);  // in an icon scene it tells the part
   hash.add(object.transform.position);
   hash.add(object.transform.rotation_degrees);
   hash.add(object.transform.scale);
   addNode(hash, object.shape, library);
   addNode(hash, object.operation, library);
   for (const auto& modifier : object.modifiers)
   {
      addNode(hash, modifier, library);
   }
   for (const auto& child : object.children)
   {
      addObject(hash, child, library);
   }
}

/// \param shown the node the tile stands for, if any
std::string keyOf(const TileSubject& subject, const NodeType* shown, const NodeLibrary& library)
{
   Hash hash;
   hash.add(static_cast<float>(drawing_revision));
   if (shown != nullptr)
   {
      hash.add(shown->code);
      for (const auto& parameter : shown->parameters)
      {
         hash.add(parameter.name);
         hash.add(parameter.default_value);
      }
   }
   addObject(hash, subject.scene.root(), library);
   // the shader files with the helpers of the nodes' code; the scene code holds those it needs word for word
   const auto code = generateSceneCode(subject.scene, library, ParameterBinding::Live).code;
   for (const char* file :
        {"shaders/fasteners.glsl",
         "shaders/machineparts.glsl",
         "shaders/rock.glsl",
         "shaders/pointlistpieces.glsl",
         "shaders/textdistance.glsl",
         "shaders/balllist.glsl"})
   {
      if (const auto text = embeddedText(file); !text.empty() && code.contains(text))
      {
         hash.add(text);
      }
   }
   return hash.text();
}

void forEachId(const SceneObject& object, const std::function<void(int)>& use)
{
   use(object.id);
   for (const auto& child : object.children)
   {
      forEachId(child, use);
   }
}

void forgetNames(SceneObject& object)
{
   object.name.clear();
   for (auto& child : object.children)
   {
      forgetNames(child);
   }
}

int highestId(const SceneObject& object)
{
   int highest = 0;
   forEachId(object, [&](int id) { highest = std::max(highest, id); });
   return highest;
}

std::expected<TileSubject, std::string>
iconSubject(std::string id, const std::filesystem::path& file, const NodeType* shown, const NodeLibrary& library)
{
   TileSubject subject;
   subject.id = std::move(id);
   subject.from_above = true;
   Scene icon;
   std::string error;
   if (!loadScene(file, library, icon, error))
   {
      return std::unexpected(pathToUtf8(file) + ": " + error);
   }
   subject.scene.setNextId(icon.nextId());  // the objects keep their ids
   auto all = subject.scene.makeGroup("Icon", *library.find("union"));
   for (const auto& child : icon.root().children)
   {
      if (child.kind != SceneObject::Kind::Light)
      {
         all.children.push_back(child);
      }
   }
   subject.object_id = subject.scene.insert(std::move(all), subject.scene.root().id, 0);
   for (const auto& child : subject.scene.find(subject.object_id)->children)
   {
      const auto part = (child.name == "Light")  ? iconpicture::Part::Light
                        : (child.name == "Dark") ? iconpicture::Part::Dark
                                                 : iconpicture::Part::Colour;
      forEachId(child, [&](int object_id) { subject.parts[object_id] = part; });
   }
   subject.key = keyOf(subject, shown, library);
   return subject;
}
}  // namespace

TileSubject tilesubject::forNode(const NodeType& type, const NodeLibrary& library)
{
   TileSubject subject;
   subject.id = type.id;
   subject.kind = type.kind;
   subject.cutter = type.cutter;
   auto& scene = subject.scene;
   auto object = (type.kind == NodeKind::Pattern) ? reliefSample(scene, type, library) : scene.makeShape(type, *library.find("union"));
   for (const auto& sample : sample_values)
   {
      if (const int index = (type.id == sample.id) ? type.parameterIndex(sample.parameter) : -1; index >= 0)
      {
         object.shape.values[static_cast<std::size_t>(index)].x = sample.value;
      }
   }
   if (const auto* extrude = library.find("extrude"); (type.kind == NodeKind::Profile) && (extrude != nullptr))
   {
      auto& plate = object.modifiers.emplace_back(NodeInstance::fromType(*extrude));
      if (const int height = extrude->parameterIndex("height"); height >= 0)
      {
         plate.values[static_cast<std::size_t>(height)].x = profile_height_mm;
      }
   }
   object.name = type.id;
   subject.object_id = scene.insert(std::move(object), scene.root().id, 0);
   subject.key = keyOf(subject, &type, library);
   return subject;
}

TileSubject tilesubject::forPart(const std::string& id, SceneObject object, const NodeLibrary& library)
{
   TileSubject subject;
   subject.id = id;
   subject.upright = true;
   forgetNames(object);
   // the group is what the picture turns to the viewer; the part keeps its own rotation and size
   auto group = subject.scene.makeGroup("Part", *library.find("union"));
   subject.scene.setNextId(1 + highestId(object));
   group.id = subject.scene.nextId();
   group.children.push_back(std::move(object));
   subject.object_id = subject.scene.insert(std::move(group), subject.scene.root().id, 0);
   subject.key = keyOf(subject, nullptr, library);
   return subject;
}

std::expected<std::vector<TileSubject>, std::string>
tilesubject::shipped(const NodeLibrary& library, const std::filesystem::path& icon_scenes)
{
   std::vector<TileSubject> subjects;
   for (const auto& [id, file] : symbols)
   {
      auto subject = iconSubject(id, icon_scenes / file, nullptr, library);
      if (!subject)
      {
         return std::unexpected(subject.error());
      }
      subjects.push_back(std::move(*subject));
   }
   TileSubject box;
   box.id = shadow_box;
   std::string error;
   auto silhouettes = shadowbox::make(box.scene, library, shadowbox::defaultSilhouettes(), error);
   if (!silhouettes)
   {
      return std::unexpected(error);
   }
   box.object_id = box.scene.insert(std::move(*silhouettes), box.scene.root().id, 0);
   box.key = keyOf(box, nullptr, library);
   subjects.push_back(std::move(box));

   std::vector<const NodeType*> types = library.offered(NodeKind::Primitive);
   std::ranges::copy(library.offered(NodeKind::Profile), std::back_inserter(types));
   for (const auto& match : partsearch::find(library, ""))
   {
      if (std::ranges::find(types, match.part) == types.end())
      {
         types.push_back(match.part);
      }
   }
   for (const auto* type : types)
   {
      if (std::ranges::find(shapes_with_icon, type->id, [](const char* id) { return std::string_view(id); }) == shapes_with_icon.end())
      {
         subjects.push_back(forNode(*type, library));
         continue;
      }
      auto subject = iconSubject(type->id, icon_scenes / "shapes" / (type->id + ".isoform"), type, library);
      if (!subject)
      {
         return std::unexpected(subject.error());
      }
      subjects.push_back(std::move(*subject));
   }
   return subjects;
}

std::string tilesubject::picturePath(std::string_view id)
{
   return "resources/tiles/" + std::string(id) + ".png";
}
