#include "core/userparts.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <exception>
#include <glm/common.hpp>
#include <set>
#include <utility>

#include "core/filepaths.h"
#include "core/geartrain.h"
#include "core/scenejson.h"

namespace
{
constexpr const char* extension = ".isoform";
constexpr std::string_view id_prefix = "my_part-";  // no node id has a hyphen

std::string lowered(std::string_view text)
{
   std::string result(text);
   std::ranges::transform(result, result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return result;
}

/// \brief the name without spaces around it.
std::string trimmed(std::string_view name)
{
   const auto first = name.find_first_not_of(" \t");
   return (first == std::string_view::npos) ? std::string() : std::string(name.substr(first, name.find_last_not_of(" \t") + 1 - first));
}

/// \brief a file that does not exist yet. The number is always there: "con" or "nul" alone cannot be a file on Windows.
std::filesystem::path freePath(const std::filesystem::path& folder, std::string_view name)
{
   constexpr std::size_t longest = 40;
   std::string stem;
   for (const char c : lowered(name.substr(0, longest)))
   {
      if (((c >= 'a') && (c <= 'z')) || ((c >= '0') && (c <= '9')))
      {
         stem += c;
      }
      else if (!stem.empty() && (stem.back() != '_'))
      {
         stem += '_';
      }
   }
   if (stem.empty() || (stem.back() != '_'))
   {
      stem += stem.empty() ? "part_" : "_";
   }
   std::error_code error;
   for (int number = 1;; ++number)
   {
      auto path = folder / (stem + std::to_string(number) + extension);
      if (!std::filesystem::exists(path, error))
      {
         return path;
      }
   }
}

/// \brief reads a part's file; throws nothing, whatever the file holds.
std::expected<UserPart, std::string> read(const std::filesystem::path& path, const NodeLibrary& library)
{
   try
   {
      Scene scene;
      std::string error;
      if (!loadScene(path, library, scene, error))
      {
         return std::unexpected(error);
      }
      auto& objects = scene.root().children;
      if (objects.size() != 1)
      {
         return std::unexpected("a part is one object or group, this file has " + std::to_string(objects.size()));
      }
      if (!hasVisibleGeometry(objects.front()))
      {
         return std::unexpected("it has nothing to show");
      }
      UserPart part;
      part.path = path;
      part.object = std::move(objects.front());
      part.card.id = std::string(id_prefix) + pathToUtf8(path.stem());
      part.card.name = part.object.name;
      part.card.category = UserParts::group;
      return part;
   }
   catch (const std::exception& exception)
   {
      return std::unexpected(exception.what());
   }
}

void collectIds(const SceneObject& object, std::set<int>& ids)
{
   ids.insert(object.id);
   for (const auto& child : object.children)
   {
      collectIds(child, ids);
   }
}

/// \brief frees gears from drivers that are not in the part: their numbers would name other objects elsewhere.
void dropOutsideDrivers(SceneObject& object, const std::set<int>& inside)
{
   if (hasDriver(object.drive) && !inside.contains(object.drive.driver_id))
   {
      object.drive = {};
   }
   for (auto& child : object.children)
   {
      dropOutsideDrivers(child, inside);
   }
}

/// \brief the listed objects in the order of the scene, without those inside another listed one.
void collectListed(const SceneObject& object, const std::vector<int>& ids, std::vector<const SceneObject*>& listed)
{
   for (const auto& child : object.children)
   {
      if (std::ranges::find(ids, child.id) != ids.end())
      {
         listed.push_back(&child);
      }
      else
      {
         collectListed(child, ids, listed);
      }
   }
}

bool hasName(const SceneObject& object, const std::string& name)
{
   return (object.name == name) || std::ranges::any_of(object.children, [&](const SceneObject& child) { return hasName(child, name); });
}
}  // namespace

std::vector<std::string> UserParts::load(const std::filesystem::path& folder, const NodeLibrary& library)
{
   _folder = folder;
   _parts.clear();
   std::vector<std::string> messages;
   std::error_code error;
   for (std::filesystem::directory_iterator it(folder, error), end; !error && (it != end); it.increment(error))
   {
      if (it->path().extension() != extension)
      {
         continue;
      }
      auto part = read(it->path(), library);
      if (!part)
      {
         messages.push_back("The part in " + pathToUtf8(it->path()) + " cannot be used: " + part.error());
         continue;
      }
      part->revision = ++_last_revision;
      _parts.push_back(std::move(*part));
   }
   std::ranges::sort(_parts, {}, [](const UserPart& part) { return std::pair(lowered(part.card.name), part.card.id); });
   return messages;
}

const std::vector<UserPart>& UserParts::all() const
{
   return _parts;
}

std::vector<const NodeType*> UserParts::cards() const
{
   std::vector<const NodeType*> result;
   for (const auto& part : _parts)
   {
      result.push_back(&part.card);
   }
   return result;
}

const UserPart* UserParts::find(std::string_view id) const
{
   const auto found = std::ranges::find_if(_parts, [&](const UserPart& part) { return part.card.id == id; });
   return (found != _parts.end()) ? &*found : nullptr;
}

std::string UserParts::nameProblem(std::string_view name, std::string_view id) const
{
   const auto wanted = lowered(trimmed(name));
   if (wanted.empty())
   {
      return "The part needs a name.";
   }
   const auto taken =
      std::ranges::find_if(_parts, [&](const UserPart& part) { return (part.card.id != id) && (lowered(part.card.name) == wanted); });
   return (taken != _parts.end()) ? ("You already have a part called " + taken->card.name + ".") : std::string();
}

std::string UserParts::freeName(const std::string& name) const
{
   const auto base = trimmed(name).empty() ? std::string("Part") : trimmed(name);
   auto result = base;
   for (int number = 2; !nameProblem(result).empty(); ++number)
   {
      result = base + " " + std::to_string(number);
   }
   return result;
}

std::string UserParts::write(const std::filesystem::path& path, SceneObject object, const NodeLibrary& library)
{
   std::error_code error;
   std::filesystem::create_directories(_folder, error);
   Scene scene;
   scene.insert(std::move(object), scene.root().id, 0);
   // written beside the file first, so that a full disk does not cost the part that was there
   auto partial = path;
   partial += ".new";
   std::string problem;
   if (!saveScene(partial, scene, library, problem))
   {
      std::filesystem::remove(partial, error);
      return problem;
   }
   auto part = read(partial, library);
   if (!part)
   {
      std::filesystem::remove(partial, error);
      return part.error();
   }
   std::filesystem::rename(partial, path, error);
   if (error)
   {
      const auto reason = error.message();
      std::filesystem::remove(partial, error);
      return "cannot write " + pathToUtf8(path) + ": " + reason;
   }
   // the part as it was read back: the same now as after a restart
   part->path = path;
   part->card.id = std::string(id_prefix) + pathToUtf8(path.stem());
   part->revision = ++_last_revision;
   std::erase_if(_parts, [&](const UserPart& old) { return old.card.id == part->card.id; });
   _parts.push_back(std::move(*part));
   std::ranges::sort(_parts, {}, [](const UserPart& one) { return std::pair(lowered(one.card.name), one.card.id); });
   return {};
}

std::expected<std::string, std::string> UserParts::add(const std::string& name, SceneObject object, const NodeLibrary& library)
{
   if (auto problem = nameProblem(name); !problem.empty())
   {
      return std::unexpected(problem);
   }
   object.name = trimmed(name);
   const auto path = freePath(_folder, object.name);
   if (auto problem = write(path, std::move(object), library); !problem.empty())
   {
      return std::unexpected(problem);
   }
   return std::string(id_prefix) + pathToUtf8(path.stem());
}

std::string UserParts::rename(std::string_view id, const std::string& name, const NodeLibrary& library)
{
   const auto* part = find(id);
   if (part == nullptr)
   {
      return "This part is gone.";
   }
   if (auto problem = nameProblem(name, id); !problem.empty())
   {
      return problem;
   }
   auto object = part->object;
   object.name = trimmed(name);
   const auto path = part->path;
   return write(path, std::move(object), library);
}

std::string UserParts::replace(std::string_view id, SceneObject object, const NodeLibrary& library)
{
   const auto* part = find(id);
   if (part == nullptr)
   {
      return "This part is gone.";
   }
   object.name = part->card.name;
   const auto path = part->path;
   return write(path, std::move(object), library);
}

std::string UserParts::remove(std::string_view id)
{
   const auto* part = find(id);
   if (part == nullptr)
   {
      return {};
   }
   std::error_code error;
   std::filesystem::remove(part->path, error);
   if (error)
   {
      return "cannot delete " + pathToUtf8(part->path) + ": " + error.message();
   }
   std::erase_if(_parts, [&](const UserPart& old) { return old.card.id == id; });
   return {};
}

bool userparts::isPartId(std::string_view id)
{
   return id.starts_with(id_prefix);
}

std::filesystem::path userparts::defaultFolder()
{
   return settingsFolder() / "parts";
}

glm::vec3 userparts::pivotOf(const Scene& scene, const std::vector<int>& ids, const std::function<std::optional<Bounds>(int)>& bounds_of)
{
   std::vector<const SceneObject*> listed;
   collectListed(scene.root(), ids, listed);
   if (listed.empty())
   {
      return glm::vec3(0.0f);
   }
   const glm::vec3 own(scene.worldMatrix(listed.front()->id)[3]);
   if ((listed.size() == 1) && (listed.front()->kind == SceneObject::Kind::Shape))
   {
      return own;
   }
   std::optional<Bounds> all;
   for (const auto* object : listed)
   {
      if (const auto box = bounds_of(object->id))
      {
         all = all ? Bounds{glm::min(all->min, box->min), glm::max(all->max, box->max)} : *box;
      }
   }
   if (!all)
   {
      return own;
   }
   const glm::vec3 pivot{0.5f * (all->min.x + all->max.x), 0.5f * (all->min.y + all->max.y), all->min.z};
   // measured boxes are a little larger than the object; half millimetres give back the floor it stands on
   constexpr float smallest_to_round = 10.0f;
   const auto size = all->max - all->min;
   return (std::max({size.x, size.y, size.z}) < smallest_to_round) ? pivot : 0.5f * glm::round(2.0f * pivot);
}

std::expected<SceneObject, std::string>
userparts::fromScene(const Scene& scene, const std::vector<int>& ids, const glm::vec3& pivot, const NodeLibrary& library)
{
   std::vector<const SceneObject*> listed;
   collectListed(scene.root(), ids, listed);
   const auto* add = library.find("union");
   if (listed.empty() || (add == nullptr))
   {
      return std::unexpected("Select an object or a group first.");
   }
   const auto in_world = [&](const SceneObject& original)
   {
      SceneObject copy = original;
      const float turned = original.transform.turn_degrees + original.transform.tick_degrees;
      copy.transform = Transform::fromMatrix(scene.worldMatrix(original.id), turned);
      copy.transform.turn_degrees = original.transform.turn_degrees;
      copy.transform.tick_degrees = original.transform.tick_degrees;
      copy.transform.position -= pivot;
      return copy;
   };
   SceneObject part;
   if (listed.size() == 1)
   {
      part = in_world(*listed.front());
      part.visible = true;
   }
   else
   {
      part.kind = SceneObject::Kind::Group;
      part.id = scene.nextId();  // the others keep their numbers, which gears refer to
      for (const auto* object : listed)
      {
         part.children.push_back(in_world(*object));
      }
   }
   if (!hasVisibleGeometry(part))
   {
      return std::unexpected("There is nothing to see in this selection. A part needs a visible shape.");
   }
   part.operation = NodeInstance::fromType(*add);
   std::set<int> inside;
   collectIds(part, inside);
   dropOutsideDrivers(part, inside);
   return part;
}

int userparts::place(Scene& scene, const UserPart& part, const glm::vec3& position)
{
   // copied in a scene of its own, so that the numbers of its objects are not mistaken for those of other objects
   Scene numbering;
   const int original = numbering.insert(part.object, numbering.root().id, 0);
   numbering.setNextId(scene.nextId());
   auto copy = numbering.duplicate(original);
   scene.setNextId(numbering.nextId());
   copy.name = part.card.name;
   for (int number = 2; hasName(scene.root(), copy.name); ++number)
   {
      copy.name = part.card.name + " " + std::to_string(number);
   }
   copy.transform.position += position;
   return scene.insert(std::move(copy), scene.root().id, static_cast<int>(scene.root().children.size()));
}
