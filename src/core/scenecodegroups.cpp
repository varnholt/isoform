#include "core/scenecodebuilder.h"

#include <algorithm>
#include <array>
#include <map>
#include <regex>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace scenecode
{

namespace
{
constexpr std::size_t least_shared_shapes = 3;  // fewer are shorter without a loop and its table
constexpr auto shared_shape_name = "SHARED_SHAPE";
constexpr auto step_start = '\x02';  // between a shape's code and what is done with it, see shareableCode()

// what the code of a group in a scene with heaps starts with
std::string heapsStart(const std::string& point, const std::string& up, const std::string& unit)
{
   return "   bool collecting = heap_collecting;\n   bool smooth_before = smooth_shapes;\n   bool tracking_before = surface_tracking;\n"
          "   vec3 world_before = world_point;\n   heap_collecting = false;\n   float shortening = 1.0;\n   vec3 point = " +
          point + ";\n   float unit = collecting ? " + unit + " : 1.0;\n   vec3 up = " + up +
          ";\n   float rise_to_world = 1.0 / (length(up) * unit);\n   up *= rise_to_world;\n";
}

// a heap follows the plain shape of its object, and measuring that leaves no look records
constexpr auto plain_shapes_start =
   "smooth_shapes = true;\n         bool tracking = surface_tracking;\n         surface_tracking = false;\n         float kept_id = "
   "surface_id;\n";
constexpr auto plain_shapes_end = "surface_id = kept_id;\n         surface_tracking = tracking;\n         smooth_shapes = false;\n";
constexpr auto heaps_end = "   if (collecting)\n   {\n      return 0.0;\n   }\n   distance_shortening = shortening;\n";

/// \brief the statements that measure a member without a heap into c. \p call takes the point q.
std::string measuredOnce(const std::string& call)
{
   return "         vec3 q = point;\n"
          "         distance_shortening = 1.0;\n"
          "         c = " +
          call +
          ";\n"
          "         float found_shortening = distance_shortening;\n";
}

/// \brief the statements that measure one member and its heap into c. \p call takes the point q; \p surrounds starts a heap of the
/// member and tells whether it reaches the point, empty when it never does; \p collects tells whether the member adds
/// the heaps of its own members.
std::string heapSteps(const std::string& call, const std::string& surrounds, const std::string& collects)
{
   const auto start_heap =
      surrounds.empty() ? std::string("            break;\n")
                        : ("            if (smooth_before || !" + surrounds + ")\n            {\n               break;\n            }\n");
   return "         // the member itself, then what its heap follows: how far it is from here, and from the place above\n"
          "         float beside = 0.0;\n"
          "         float found_id = -1.0;\n"
          "         float found_shortening = 1.0;\n"
          "         vec3 q = point;\n"
          "         // the start is always 0 or 1, but compilers cannot tell and keep one copy of the shapes instead of three\n"
          "         for (int step = (collecting ? 1 : 0) + int(min(abs(q.x), 0.0)); step < 3; step++)\n"
          "         {\n"
          "            bool hands_over = (step == 1) && !collecting && " +
          collects +
          ";\n"
          "            smooth_shapes = smooth_before || (step > 0);\n"
          "            surface_tracking = tracking_before && (step == 0);\n"
          "            heap_collecting = hands_over;\n"
          "            distance_shortening = 1.0;\n"
          "            float found = " +
          call +
          ";\n"
          "            smooth_shapes = smooth_before;\n"
          "            surface_tracking = tracking_before;\n"
          "            heap_collecting = false;\n"
          "            if (step == 0)\n"
          "            {\n"
          "               c = found;\n"
          "               found_id = surface_id;\n"
          "               found_shortening = distance_shortening;\n"
          "               ground_shortening = shortening;\n" +
          start_heap +
          "            }\n"
          "            else if (step == 1)\n"
          "            {\n"
          "               if (hands_over)\n"
          "               {\n"
          "                  break;\n"
          "               }\n"
          "               beside = found;\n"
          "               q = point + up * heapProbe();\n"
          "               world_point = world_before + vec3(0.0, 0.0, heapProbe() * rise_to_world);\n"
          "            }\n"
          "            else\n"
          "            {\n"
          "               heapAdd((point - up * heap_ground) * unit, beside * unit, found * unit);\n"
          "            }\n"
          "         }\n"
          "         world_point = world_before;\n"
          "         surface_id = found_id;\n";
}

constexpr const char* plain_union = "union";
constexpr std::size_t member_values = 16;  // numbers per member in a group's table (see writeMemberTable)
}  // namespace

std::string SceneCodeBuilder::switchCode(const std::string& value, const std::string& cases)
{
   return cases.empty() ? std::string() : ("   switch (" + value + ")\n   {\n" + cases + "   }\n");
}

std::string SceneCodeBuilder::operationCode(const std::map<std::string, int>& kinds) const
{
   std::string combine;
   std::string weight;
   for (const auto& [name, expressions] : _operations)
   {
      const auto label = "      case " + std::to_string(kinds.at(name)) + ":\n         return ";
      combine += label + expressions.first + ";\n";
      weight += label + expressions.second + ";\n";
   }
   std::string surround_code;
   if (!_surrounds.empty())
   {
      std::string surround;
      for (const auto& [name, expression] : _surrounds)
      {
         surround += "      case " + std::to_string(kinds.at(name)) + ":\n         return " + expression + ";\n";
      }
      surround_code = "bool operationSurround(int operation, float a, float c, int b)\n{\n" + switchCode("operation", surround) +
                      "   return false;\n}\n\n";
   }
   return "float operationCombine(int operation, float a, float c, int b)\n{\n" + switchCode("operation", combine) +
          "   return min(a, c);\n}\n\nfloat operationWeight(int operation, float a, float c, int b)\n{\n" +
          switchCode("operation", weight) + "   return 0.0;\n}\n\n" + surround_code;
}

std::string SceneCodeBuilder::groupCode(const std::map<std::string, int>& kinds) const
{
   std::string code;
   for (auto depth = _deepest_group; depth >= 0; --depth)
   {
      const auto next = std::to_string(depth + 1);
      std::string cases;
      for (const auto& [name, definition] : _definitions[Template::Shape])
      {
         cases += "      case " + std::to_string(kinds.at(name)) + ":\n         return " + name + "(q, b, id, look, look_base);\n";
      }
      if (depth + 1 <= _deepest_group)
      {
         for (const auto& [name, definition] : _group_templates)
         {
            cases += "      case " + std::to_string(kinds.at(name)) + ":\n         return " + name + "_" + next + "(q, b);\n";
         }
      }
      code += "float member_" + next + "(int kind, vec3 q, int b, int id, int look, int look_base)\n{\n" + switchCode("kind", cases) +
              "   return " + empty_distance + ";\n}\n\n";
      for (const auto& [name, definition] : _group_templates)
      {
         code +=
            std::regex_replace(std::regex_replace(definition, std::regex("@DEPTH@"), std::to_string(depth)), std::regex("@NEXT@"), next);
      }
   }
   return code;
}

std::map<std::string, int> SceneCodeBuilder::templateNumbers() const
{
   std::set<std::string> names;
   for (const auto& [name, code] : _definitions[Template::Shape])
   {
      names.insert(name);
   }
   for (const auto& [name, code] : _definitions[Template::Look])
   {
      names.insert(name);
   }
   for (const auto& [name, code] : _group_templates)
   {
      names.insert(name);
   }
   for (const auto& [name, code] : _operations)
   {
      names.insert(name);
   }
   std::map<std::string, int> numbers;
   for (const auto& name : names)
   {
      numbers.emplace(name, static_cast<int>(numbers.size()));
   }
   return numbers;
}

std::vector<const SceneObject*> SceneCodeBuilder::membersInOrder(const SceneObject& group) const
{
   const auto has_copies = [this](const SceneObject& object)
   {
      return std::ranges::any_of(
         object.modifiers,
         [this](const NodeInstance& modifier)
         {
            const auto* type = _library.find(modifier.type_id);
            return modifier.enabled && (type != nullptr) && type->has_copies;
         }
      );
   };
   const auto operation = [this](const SceneObject& object) { return _library.find(object.operation.type_id); };
   const auto raises_ground = [&](const SceneObject& object) { return (operation(object) != nullptr) && operation(object)->has_surround; };
   const auto only_adds = [&](const SceneObject& object)
   { return !object.visible || raises_ground(object) || (object.operation.type_id == plain_union); };

   std::vector<const SceneObject*> order;
   for (const auto& child : group.children)
   {
      order.push_back(&child);
   }
   if (order.empty() || has_copies(group))
   {
      return order;  // copies pick their original by its place in the list
   }
   for (auto heaped = order.begin() + 1; heaped != order.end(); ++heaped)
   {
      if (!(*heaped)->visible || !raises_ground(**heaped))
      {
         continue;
      }
      // the first member stays, and so does everything before a member that does more than add
      auto from = heaped;
      while ((from - 1 != order.begin()) && only_adds(**(from - 1)))
      {
         --from;
      }
      std::stable_partition(from, heaped + 1, [&](const SceneObject* child) { return raises_ground(*child) || !has_copies(*child); });
   }
   return order;
}

std::vector<GroupMember> SceneCodeBuilder::emitMembers(const SceneObject& group, const CullContext& context)
{
   std::vector<GroupMember> members;
   for (const auto* listed : membersInOrder(group))
   {
      const auto& child = *listed;
      // lights only shine: they do not take part in the combination
      if (!child.visible || (child.kind == SceneObject::Kind::Light))
      {
         continue;
      }
      // the base's operation is never used, so only later children need a valid one
      const NodeType* operation_type = nullptr;
      if (!members.empty())
      {
         operation_type = resolve(child, child.operation, NodeKind::Operation);
         if (operation_type == nullptr)
         {
            continue;
         }
      }
      const bool leaf = (child.kind == SceneObject::Kind::Shape) || (child.kind == SceneObject::Kind::Volume);
      const bool distance_only =
         leaf && operation_type != nullptr && !operation_type->has_weight && operation_type->mode != BooleanMode::Union;
      const bool collects_heaps = (operation_type != nullptr) && operation_type->has_surround && collectsHeaps(child);
      if (collects_heaps)
      {
         _collecting_groups.insert(child.id);
      }
      auto call = emitObject(child, context, distance_only);
      if (!call)
      {
         continue;
      }
      GroupMember member;
      member.id = child.id;
      member.call = std::move(*call);
      member.distance_only = distance_only;
      member.collects_heaps = collects_heaps;
      member.heap_parts = collects_heaps ? _heap_parts[child.id] : 0;
      if ((operation_type != nullptr) && _tables)
      {
         member.operation_base = _parameters.size();
         _template_base = member.operation_base;
         member.operation = makeCall(*operation_type, child.operation);
         _template_base.reset();
         member.operation_kind = operationTemplate(member.operation);
         member.box = skipBox(child, *operation_type, context);
      }
      else if (operation_type != nullptr)
      {
         member.operation = makeCall(*operation_type, child.operation, child.id, "operation");
         if (const auto skip = skipExpressions(child, *operation_type, context))
         {
            std::tie(member.skip_distance, member.skip_margin) = *skip;
         }
      }
      members.push_back(std::move(member));
   }
   return members;
}

bool SceneCodeBuilder::leavesOneRecord(const std::vector<GroupMember>& members)
{
   const auto keeps_one = [](const GroupMember& member)
   {
      const auto* type = member.operation.type;
      const auto sharp_union = (type != nullptr) && !type->has_weight && (type->mode == BooleanMode::Union);
      return member.distance_only || (sharp_union && member.call.one_record);
   };
   return !members.empty() && members.front().call.one_record && std::all_of(members.begin() + 1, members.end(), keeps_one);
}

std::string SceneCodeBuilder::measureWithHeaps(
   const GroupMember& member,
   const std::string& operand,
   const std::string& shortening,
   const std::string& up
) const
{
   const auto parts = std::to_string(member.collects_heaps ? member.heap_parts : 1);
   const std::string part = member.collects_heaps ? "heap_parts[k]" : "part";
   const std::string add = member.collects_heaps ? ("heaps_" + std::to_string(member.id) + "(point);\n")
                                                 : "heapAdd(point - up * heap_ground, heap_beside[0], heap_above[0]);\n";
   return "float " + shortening + " = 1.0;\n      vec3 up = " + up + ";\n" +
          "      float to_world = 1.0 / length(up);\n"
          "      up *= to_world;\n"
          "      bool tracking = surface_tracking;\n"
          "      bool heaped = !smooth_shapes;\n"
          "      vec3 here = world_point;\n"
          "      float kept_id = -1.0;\n"
          "      // the object, then its plain shape beside the point and above it: one loop, so its code is there once\n"
          "      for (int pass = 0; pass < 3; pass++)\n"
          "      {\n"
          "         vec3 place = (pass == 2) ? (point + up * heapProbe()) : point;\n"
          "         world_point.z = here.z + ((pass == 2) ? (heapProbe() * to_world) : 0.0);\n"
          "         distance_shortening = 1.0;\n"
          "         float part = " +
          member.call.at("place") +
          ";\n"
          "         if (pass == 0)\n"
          "         {\n"
          "            " +
          operand + " = part;\n            " + shortening +
          " = distance_shortening;\n"
          "            ground_shortening = shortening;\n"
          "            kept_id = surface_id;\n"
          "            heaped = heaped && " +
          surroundCall(member, operand) +
          ";\n"
          "            if (!heaped)\n"
          "            {\n"
          "               break;\n"
          "            }\n"
          "            smooth_shapes = true;\n"
          "            surface_tracking = false;\n"
          "            continue;\n"
          "         }\n"
          "         for (int k = 0; k < " +
          parts +
          "; k++)\n"
          "         {\n"
          "            heap_beside[k] = (pass == 1) ? " +
          part + " : heap_beside[k];\n            heap_above[k] = " + part +
          ";\n"
          "         }\n"
          "      }\n"
          "      if (heaped)\n"
          "      {\n"
          "         world_point = here;\n"
          "         " +
          add +
          "         surface_id = kept_id;\n"
          "         surface_tracking = tracking;\n"
          "         smooth_shapes = false;\n"
          "      }\n      ";
}

std::string SceneCodeBuilder::sharedCall(const GroupMember& member, const std::string& point)
{
   return std::string(shared_shape_name) + "(" + point + member.call.arguments + ", at)";
}

std::optional<std::string> SceneCodeBuilder::shareableCode(const GroupMember& member, const std::string& step) const
{
   const auto* operation = member.operation.type;
   const auto only_adds =
      (operation == nullptr) || (!operation->has_weight && !operation->has_surround && (operation->mode == BooleanMode::Union));
   const auto shape = _definitions[Template::Shape].find(member.call.function);
   if (!forShadertoy() || !only_adds || !member.call.one_record || (shape == _definitions[Template::Shape].end()))
   {
      return std::nullopt;
   }
   const auto& definition = shape->second;
   return definition.substr(definition.find("\n{\n") + 3) + step_start + step;
}

std::optional<SceneCodeBuilder::SharedShape> SceneCodeBuilder::shareShapes(const std::vector<std::string>& pieces)
{
   auto shared = similarcode::share(pieces);
   if (!shared || (shared->entries == 0))
   {
      return std::nullopt;
   }
   const auto step_at = shared->code.find(step_start);
   const auto body = shared->code.substr(0, step_at);
   const auto name = templateName("shapes_", shared->code + joined(shared->rows));
   const auto table = name + "_rows";
   const auto size = std::to_string(shared->rows.size());
   const auto step = std::regex_replace(shared->code.substr(step_at + 1), std::regex(shared_shape_name), name);
   if (!_objects_code.contains("float " + name + "("))
   {
      _objects_code += "const vec4 " + table + "[" + size + "] = vec4[" + size + "](" + joined(shared->rows) + ");\n\n" + "float " + name +
                       "(vec3 p, int b, int id, int look, int look_base, int at)\n{\n" + similarcode::readRows(body, *shared, table, "at") +
                       body;
   }
   return SharedShape{step, table, *shared};
}

std::string SceneCodeBuilder::memberStep(const GroupMember& member, const std::string& name, const std::string& call, const std::string& up)
   const
{
   std::string body;
   const auto& operation = member.operation;
   const auto combine = entryFunctionName(*operation.type, "combine");
   const auto operand = "c" + name;
   const auto start = "start" + name;

   // A sharp cut or intersection keeps the existing look. A leaf has a fixed pick id, so its record is dropped.
   std::string tracking;
   const auto sharp_union = !operation.type->has_weight && (operation.type->mode == BooleanMode::Union);
   if (sharp_union && member.call.one_record)
   {
      tracking = "id = trackNearer(first, " + start + ", d, " + operand + ", id);";
   }
   else if (member.distance_only)
   {
      tracking = "surface_slot_count = " + start + ";\n      if (abs(" + operand + ") < abs(d)) id = " + std::to_string(member.id) + ".0;";
   }
   else
   {
      std::string weight;
      if (operation.type->has_weight)
      {
         weight = entryFunctionName(*operation.type, "weight") + "(d, " + operand + operation.arguments + ")";
      }
      else if (operation.type->mode == BooleanMode::Union)
      {
         weight = "((" + operand + " < d) ? 1.0 : 0.0)";
      }
      else
      {
         // cut faces keep the look of the shape being cut
         weight = "0.0";
      }
      tracking = "id = trackMember(first, " + start + ", d, " + operand + ", " + weight + ", id);";
   }
   const bool raises_ground = operation.type->has_surround;
   // a heap needs the true distance of every part of its object (measureWithHeaps)
   const std::string measures_all = (_has_heaps && forShadertoy()) ? "smooth_shapes || " : "";
   auto measure = operand + " = " + call + ";\n      ";
   std::string measured;
   if (_has_heaps)
   {
      measure = (raises_ground && forShadertoy())
                   ? measureWithHeaps(member, operand, "shortening" + name, up)
                   : ("distance_shortening = 1.0;\n      " + measure + "float shortening" + name + " = distance_shortening;\n      " +
                      (raises_ground ? heapsOf(member, operand, up) : std::string()));
      measured = "      shortening = (" + operand + " < d) ? shortening" + name + " : shortening;\n";
   }
   // for a single record the shape that is nearest, whose look shows, is all there is to know
   const auto nearer = member.distance_only ? std::string() : ("      id = nearerShape(d, " + operand + ", id);\n");
   const auto evaluate = _one_record ? (measure.substr(0, measure.find_last_not_of(' ') + 1) + nearer + measured)
                                     : ("int " + start + " = surface_slot_count;\n      " + measure +
                                        "if (surface_tracking)\n      {\n         " + tracking + "\n      }\n" + measured);
   if (member.skip_distance.empty())
   {
      body += "   float " + operand + ";\n   {\n      " + evaluate + "   }\n";
   }
   else
   {
      // far from the box the box distance stands in, and the look and id of what is there already stay; a heap reaches
      // further than its object, but only near the ground
      const auto in_heap = raises_ground ? (" || (!smooth_shapes && " + surroundCall(member, operand) + ")") : std::string();
      body += "   float " + operand + " = " + member.skip_distance + ";\n" + (raises_ground ? "   ground_shortening = shortening;\n" : "") +
              "   if (" + measures_all + "(" + operand + " <= abs(d) + " + member.skip_margin + ")" + in_heap + ")\n   {\n      " +
              evaluate + "   }\n";
   }
   body += "   d = " + combine + "(d, " + operand + operation.arguments + ");\n";
   if (raises_ground)
   {
      body += "   shortening = (d < " + operand + ") ? heapShortening(d) : shortening;\n";
   }
   return body;
}

std::string
SceneCodeBuilder::groupBody(const std::vector<GroupMember>& members, const std::string& point, const std::string& up, bool notes_parts)
{
   auto body = "   int first = surface_slot_count;\n   surface_id = -1.0;\n" +
               std::string(_has_heaps ? "   distance_shortening = 1.0;\n" : "") + "   float d = " + members.front().call.at(point) +
               ";\n   float id = surface_id;\n" + (notes_parts ? "   heap_parts[0] = d;\n" : "");
   if (_has_heaps)
   {
      body += "   vec3 point = " + point + ";\n   float shortening = distance_shortening;\n";
   }
   for (std::size_t i = 1; i < members.size();)
   {
      // shapes in a row that differ only in their numbers, such as pebbles, stand in the shader once
      std::vector<std::string> alike;
      std::string shape;
      for (auto next = i; next < members.size(); ++next)
      {
         const auto piece = shareableCode(members[next], memberStep(members[next], "_part", sharedCall(members[next], point), up));
         if (!piece || (!alike.empty() && (similarcode::shapeOf(*piece) != shape)))
         {
            break;
         }
         shape = alike.empty() ? similarcode::shapeOf(*piece) : shape;
         alike.push_back(*piece);
      }
      if (const auto shared = (alike.size() >= least_shared_shapes) ? shareShapes(alike) : std::nullopt)
      {
         const auto entries = std::to_string(shared->shared.entries);
         body += "   for (int i = 0; i < " + std::to_string(alike.size()) + "; i++)\n   {\n   int at = i * " + entries + ";\n" +
                 similarcode::readRows(shared->step, shared->shared, shared->table, "at") + shared->step +
                 (notes_parts ? ("   heap_parts[i + " + std::to_string(i) + "] = c_part;\n") : std::string()) + "   }\n";
         i += alike.size();
         continue;
      }
      body += memberStep(members[i], std::to_string(members[i].id), members[i].call.at(point), up);
      body += notes_parts ? ("   heap_parts[" + std::to_string(i) + "] = c" + std::to_string(members[i].id) + ";\n") : std::string();
      ++i;
   }
   if (_has_heaps)
   {
      body += "   distance_shortening = shortening;\n";
   }
   return body + "   surface_id = id;\n";
}

std::string SceneCodeBuilder::groupLoop(const std::string& point)
{
   return "   int count = int(P[b]);\n"
          "   if (count == 0)\n"
          "   {\n"
          "      surface_id = -1.0;\n"
          "      return " +
          std::string(empty_distance) +
          ";\n"
          "   }\n"
          "   int table = int(P[b + 1]) / 4;\n"
          "   int first = surface_slot_count;\n"
          "   surface_id = -1.0;\n"
          "   float d = 0.0;\n"
          "   float id = -1.0;\n"
          "   for (int i = 0; i < count; i++)\n"
          "   {\n"
          "      int m = table + 4 * i;\n"
          "      vec4 r1 = PV[m + 1];\n"
          "      int flags = int(r1.w);\n"
          "      float c = 0.0;\n"
          "      bool evaluate = true;\n"
          "      // far from the box the box distance stands in, and the look and id of what is there already stay\n"
          "      if ((i > 0) && ((flags & 1) != 0))\n"
          "      {\n"
          "         vec4 lo = PV[m + 2];\n"
          "         vec4 hi = PV[m + 3];\n"
          "         c = boxDistance(world_point, lo.xyz, hi.xyz) * lo.w;\n"
          "         evaluate = (c <= abs(d) + hi.w);\n"
          "      }\n"
          "      if (evaluate)\n"
          "      {\n"
          "         vec4 r0 = PV[m];\n"
          "         int start = surface_slot_count;\n"
          "         c = member_@NEXT@(int(r0.x), " +
          point +
          ", int(r0.y), int(r0.z), int(r0.w), int(r1.x));\n"
          "         if (i == 0)\n"
          "         {\n"
          "            id = surface_id;\n"
          "         }\n"
          "         else if (surface_tracking)\n"
          "         {\n"
          "            // a sharp cut or intersection by a shape keeps the existing look; its record is dropped\n"
          "            if ((flags & 2) != 0)\n"
          "            {\n"
          "               surface_slot_count = start;\n"
          "               id = (abs(c) < abs(d)) ? r0.z : id;\n"
          "            }\n"
          "            else\n"
          "            {\n"
          "               id = trackMember(first, start, d, c, operationWeight(int(r1.y), d, c, int(r1.z)), id);\n"
          "            }\n"
          "         }\n"
          "      }\n"
          "      d = (i == 0) ? c : operationCombine(int(r1.y), d, c, int(r1.z));\n"
          "   }\n"
          "   surface_id = id;\n";
}

std::string SceneCodeBuilder::pickedMember(const std::vector<GroupMember>& members, const std::string& point)
{
   if (_tables)
   {
      return "   int count = int(P[b]);\n"
             "   if (count == 0)\n"
             "   {\n"
             "      continue;\n"
             "   }\n"
             "   int m = int(P[b + 1]) / 4 + 4 * min(int(place.pick * float(count)), count - 1);\n"
             "   vec4 r0 = PV[m];\n"
             "   c = member_@NEXT@(int(r0.x), " +
             point + ", int(r0.y), int(r0.z), int(r0.w), int(PV[m + 1].x));\n";
   }
   std::string statements =
      "   int pick = min(int(place.pick * " + std::to_string(members.size()) + ".0), " + std::to_string(members.size() - 1) + ");\n";
   std::vector<std::string> alike;
   for (const auto& member : members)
   {
      if (const auto piece = shareableCode(member, "   c = " + sharedCall(member, point) + ";\n"))
      {
         alike.push_back(*piece);
      }
   }
   const auto all_alike =
      (alike.size() == members.size()) && (alike.size() >= least_shared_shapes) &&
      std::ranges::all_of(
         alike, [shape = similarcode::shapeOf(alike.front())](const std::string& piece) { return similarcode::shapeOf(piece) == shape; }
      );
   if (const auto shared = all_alike ? shareShapes(alike) : std::nullopt)
   {
      return statements + "   int at = pick * " + std::to_string(shared->shared.entries) + ";\n" +
             similarcode::readRows(shared->step, shared->shared, shared->table, "at") + shared->step;
   }
   for (std::size_t i = 0; i < members.size(); ++i)
   {
      statements += std::string("   ") + ((i > 0) ? "else " : "") + "if (pick == " + std::to_string(i) +
                    ")\n   {\n      c = " + members[i].call.at(point) + ";\n   }\n";
   }
   return statements;
}

std::string SceneCodeBuilder::surroundCall(const GroupMember& member, const std::string& operand) const
{
   return entryFunctionName(*member.operation.type, "surround") + "(d, " + operand + member.operation.arguments + ")";
}

std::string SceneCodeBuilder::heapsOf(const GroupMember& member, const std::string& operand, const std::string& up) const
{
   auto code = "ground_shortening = shortening;\n      if (!smooth_shapes && " + surroundCall(member, operand) + ")\n      {\n         " +
               plain_shapes_start;
   if (member.collects_heaps)
   {
      code += "         heaps_" + std::to_string(member.id) + "(point);\n";
   }
   else
   {
      code += heapAddition(member, up, "1.0");
   }
   return code + "         " + plain_shapes_end + "      }\n      ";
}

std::string SceneCodeBuilder::heapAddition(const GroupMember& member, const std::string& up, const std::string& unit) const
{
   return "         {\n            vec3 up = " + up + ";\n            float to_world = 1.0 / (length(up) * " + unit +
          ");\n            up *= to_world;\n            float beside = " + member.call.at("point") +
          ";\n            vec3 here = world_point;\n            world_point.z += heapProbe() * to_world;\n            float above = " +
          member.call.at("(point + up * heapProbe())") +
          ";\n            world_point = here;\n            heapAdd((point - up * heap_ground) * " + unit + ", beside * " + unit +
          ", above * " + unit + ");\n         }\n";
}

std::string SceneCodeBuilder::heapsFunction(
   const std::string& name,
   const std::vector<GroupMember>& members,
   const std::string& points,
   const std::string& point,
   const std::string& up,
   const std::string& unit
) const
{
   auto code = "void heaps_" + name + "(vec3 p)\n{\n" + points + "   vec3 point = " + point + ";\n";
   if (forShadertoy())
   {
      code += "   vec3 up = " + up + ";\n   up *= 1.0 / (length(up) * " + unit + ");\n   for (int k = 0; k < " +
              std::to_string(members.size()) + "; k++)\n   {\n      heapAdd((point - up * heap_ground) * " + unit + ", heap_beside[k] * " +
              unit + ", heap_above[k] * " + unit + ");\n   }\n";
      return code + "}\n\n";
   }
   for (const auto& member : members)
   {
      const auto addition = heapAddition(member, up, unit);
      code += member.skip_distance.empty() ? addition : ("   if (" + member.skip_distance + " * " + unit + " < heapReach())\n" + addition);
   }
   return code + "}\n\n";
}

std::string SceneCodeBuilder::heapedGroupLoop(const std::string& point, const std::string& up, const std::string& unit, bool measures_heaps)
{
   const std::string member = "member_@NEXT@(int(r0.x), q, int(r0.y), int(r0.z), int(r0.w), int(r1.x))";
   return heapsStart(point, up, unit) +
          "   int count = int(P[b]);\n"
          "   surface_id = -1.0;\n"
          "   if (count == 0)\n"
          "   {\n"
          "      return " +
          std::string(empty_distance) +
          ";\n"
          "   }\n"
          "   int table = int(P[b + 1]) / 4;\n"
          "   int first = surface_slot_count;\n"
          "   float d = 0.0;\n"
          "   float id = -1.0;\n"
          "   for (int i = 0; i < count; i++)\n"
          "   {\n"
          "      int m = table + 4 * i;\n"
          "      vec4 r0 = PV[m];\n"
          "      vec4 r1 = PV[m + 1];\n"
          "      int flags = int(r1.w);\n"
          "      float c = 0.0;\n"
          "      bool evaluate = true;\n"
          "      if ((i > 0) && ((flags & 1) != 0))\n"
          "      {\n"
          "         vec4 lo = PV[m + 2];\n"
          "         vec4 hi = PV[m + 3];\n"
          "         c = boxDistance(world_point, lo.xyz, hi.xyz) * lo.w;\n"
          "         ground_shortening = shortening;\n"
          "         evaluate = collecting ? (c * unit < heapReach()) : (c <= abs(d) + hi.w);\n"
          "         evaluate = evaluate || (((flags & 8) != 0) && !smooth_before && operationSurround(int(r1.y), d, c, int(r1.z)));\n"
          "      }\n"
          "      if (evaluate)\n"
          "      {\n"
          "         int start = surface_slot_count;\n" +
          (measures_heaps ? heapSteps(member, "((i > 0) && operationSurround(int(r1.y), d, c, int(r1.z)))", "((flags & 4) != 0)")
                          : measuredOnce(member)) +
          "         if (i == 0)\n"
          "         {\n"
          "            id = surface_id;\n"
          "         }\n"
          "         else if (surface_tracking)\n"
          "         {\n"
          "            // a sharp cut or intersection by a shape keeps the existing look; its record is dropped\n"
          "            if ((flags & 2) != 0)\n"
          "            {\n"
          "               surface_slot_count = start;\n"
          "               id = (abs(c) < abs(d)) ? r0.z : id;\n"
          "            }\n"
          "            else\n"
          "            {\n"
          "               id = trackMember(first, start, d, c, operationWeight(int(r1.y), d, c, int(r1.z)), id);\n"
          "            }\n"
          "         }\n"
          "         shortening = ((i == 0) || (c < d)) ? found_shortening : shortening;\n"
          "      }\n"
          "      d = (i == 0) ? c : operationCombine(int(r1.y), d, c, int(r1.z));\n"
          "      shortening = (((flags & 8) != 0) && (d < c)) ? heapShortening(d) : shortening;\n"
          "   }\n" +
          heaps_end + "   surface_id = id;\n";
}

bool SceneCodeBuilder::holdsHeap(const SceneObject& object) const
{
   const auto* operation = _library.find(object.operation.type_id);
   return object.visible && (((operation != nullptr) && operation->has_surround) ||
                             std::ranges::any_of(object.children, [this](const SceneObject& child) { return holdsHeap(child); }));
}

bool SceneCodeBuilder::collectsHeaps(const SceneObject& group) const
{
   if (group.kind != SceneObject::Kind::Group)
   {
      return false;
   }
   const bool changed = std::ranges::any_of(group.modifiers, [](const NodeInstance& modifier) { return modifier.enabled; });
   return !changed && std::ranges::all_of(
                         group.children,
                         [&, this](const SceneObject& child)
                         {
                            const auto* operation = _library.find(child.operation.type_id);
                            return !child.visible || (&child == &group.children.front()) ||
                                   ((operation != nullptr) && (operation->mode == BooleanMode::Union));
                         }
                      );
}

std::string SceneCodeBuilder::heapUp(const glm::mat4& world_to_object, const std::string& world_to_object_code)
{
   if (!world_to_object_code.empty())
   {
      return "mat3(" + world_to_object_code + ") * vec3(0.0, 0.0, 1.0)";
   }
   return vector3(glm::mat3(world_to_object) * glm::vec3(0.0f, 0.0f, 1.0f));
}

void SceneCodeBuilder::writeMemberTable(std::size_t group_base, const std::vector<GroupMember>& members)
{
   // the table is read four numbers at a time (PV[]), so it starts at a multiple of four
   _parameters.resize((_parameters.size() + 3) / 4 * 4, 0.0f);
   const auto table = _parameters.size();
   for (const auto& member : members)
   {
      const auto at = _parameters.size();
      _parameters.resize(at + member_values, 0.0f);
      const auto kind = [&](std::size_t slot, const std::string& name)
      {
         _parameters[slot] = -1.0f;
         if (!name.empty())
         {
            _kind_fixups.emplace_back(slot, name);
         }
      };
      kind(at, member.call.kind);
      _parameters[at + 1] = static_cast<float>(member.call.base);
      _parameters[at + 2] = static_cast<float>(member.id);
      kind(at + 3, member.call.look);
      _parameters[at + 4] = static_cast<float>(member.call.look_base);
      kind(at + 5, member.operation_kind);
      _parameters[at + 6] = static_cast<float>(member.operation_base);
      _parameters[at + 7] = static_cast<float>(
         (member.box ? 1 : 0) + (member.distance_only ? 2 : 0) + (member.collects_heaps ? 4 : 0) +
         (((member.operation.type != nullptr) && member.operation.type->has_surround) ? 8 : 0)
      );
      if (member.box)
      {
         const auto& box = *member.box;  // lo, hi, to group units, margin
         const std::array<float, 8> values{box[0], box[1], box[2], box[6], box[3], box[4], box[5], box[7]};
         std::copy(values.begin(), values.end(), _parameters.begin() + static_cast<std::ptrdiff_t>(at + 8));
      }
   }
   _parameters[group_base] = static_cast<float>(members.size());
   _parameters[group_base + 1] = static_cast<float>(table);
}

std::string SceneCodeBuilder::operationTemplate(const NodeCall& operation)
{
   const auto combine = entryFunctionName(*operation.type, "combine") + "(a, c" + operation.arguments + ")";
   std::string weight = "0.0";  // cut faces keep the look of the shape being cut
   if (operation.type->has_weight)
   {
      weight = entryFunctionName(*operation.type, "weight") + "(a, c" + operation.arguments + ")";
   }
   else if (operation.type->mode == BooleanMode::Union)
   {
      weight = "((c < a) ? 1.0 : 0.0)";
   }
   const auto name = templateName("operation_", combine + " " + weight);
   _operations.try_emplace(name, combine, weight);
   if (operation.type->has_surround)
   {
      _surrounds.try_emplace(name, entryFunctionName(*operation.type, "surround") + "(a, c" + operation.arguments + ")");
   }
   return name;
}

std::string SceneCodeBuilder::kindPlaceholder(const std::string& name)
{
   return "@K:" + name + "@";
}

}  // namespace scenecode
