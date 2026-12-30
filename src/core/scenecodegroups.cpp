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
// what the code of a group in a scene with heaps starts with
std::string heapsStart(const std::string& point, const std::string& up, const std::string& unit)
{
   return "   bool collecting = heap_collecting;\n   bool smooth_before = smooth_shapes;\n   bool tracking_before = surface_tracking;\n"
          "   heap_collecting = false;\n   float shortening = 1.0;\n   vec3 point = " +
          point + ";\n   float unit = collecting ? " + unit + " : 1.0;\n   vec3 up = " + up + " / unit;\n";
}

constexpr auto heaps_end = "   if (collecting)\n   {\n      return 0.0;\n   }\n   distance_shortening = shortening;\n";

/// \brief the statements that measure one member into c. \p call takes the point q; \p surrounds starts a heap of the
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
          "         for (int step = collecting ? 1 : 0; step < 3; step++)\n"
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
          "            }\n"
          "            else\n"
          "            {\n"
          "               heapAdd((point - up * heap_ground) * unit, beside * unit, found * unit);\n"
          "            }\n"
          "         }\n"
          "         surface_id = found_id;\n";
}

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

std::vector<GroupMember> SceneCodeBuilder::emitMembers(const SceneObject& group, const CullContext& group_context)
{
   // Some operations shape the surface by distances well away from it. Where a box distance takes over from a shape's own
   // distance, that surface would get a step or a crease, so everything up to the last such operation goes without boxes.
   const auto follows_distance = [this](const SceneObject& child)
   {
      const auto* operation = _library.find(child.operation.type_id);
      return child.visible && (operation != nullptr) && operation->follows_distance;
   };
   const auto last_following = std::ranges::find_if(group.children.rbegin(), group.children.rend(), follows_distance).base();
   std::vector<GroupMember> members;
   for (auto child_position = group.children.begin(); child_position != group.children.end(); ++child_position)
   {
      const auto& child = *child_position;
      auto context = group_context;
      context.allowed = context.allowed && (child_position >= last_following);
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
      auto call = emitObject(child, context, distance_only);
      if (!call)
      {
         continue;
      }
      GroupMember member;
      member.id = child.id;
      member.call = std::move(*call);
      member.distance_only = distance_only;
      member.collects_heaps = (operation_type != nullptr) && operation_type->has_surround && collectsHeaps(child);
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

std::string SceneCodeBuilder::groupBody(const std::vector<GroupMember>& members, const std::string& point) const
{
   auto body = "   int first = surface_slot_count;\n   surface_id = -1.0;\n   float d = " + members.front().call.at(point) +
               ";\n   float id = surface_id;\n";
   for (auto i = 1u; i < members.size(); ++i)
   {
      const auto child = std::to_string(members[i].id);
      const auto& member = members[i];
      const auto& operation = member.operation;
      const auto combine = entryFunctionName(*operation.type, "combine");
      const auto operand = "c" + child;
      const auto start = "start" + child;

      // A sharp cut or intersection keeps the existing look. A leaf has a fixed pick id, so its record is dropped.
      std::string tracking;
      if (member.distance_only)
      {
         tracking = "surface_slot_count = " + start + ";\n      if (abs(" + operand + ") < abs(d)) id = " + child + ".0;";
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
      const auto evaluate = "int " + start + " = surface_slot_count;\n      " + operand + " = " + member.call.at(point) +
                            ";\n      if (surface_tracking)\n      {\n         " + tracking + "\n      }\n";
      if (member.skip_distance.empty())
      {
         body += "   float " + operand + ";\n   {\n      " + evaluate + "   }\n";
      }
      else
      {
         // far from the box the box distance stands in, and the look and id of what is there already stay
         body += "   float " + operand + " = " + member.skip_distance + ";\n   if (" + operand + " <= abs(d) + " + member.skip_margin +
                 ")\n   {\n      " + evaluate + "   }\n";
      }
      body += "   d = " + combine + "(d, " + operand + operation.arguments + ");\n";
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

std::string SceneCodeBuilder::heapedGroupBody(
   const std::vector<GroupMember>& members,
   const std::string& point,
   const std::string& up,
   const std::string& unit
) const
{
   auto body = heapsStart(point, up, unit) +
               "   int first = surface_slot_count;\n   surface_id = -1.0;\n   float d = 0.0;\n   float id = -1.0;\n   float c = 0.0;\n";
   for (const auto& member : members)
   {
      const bool is_base = (member.operation.type == nullptr);
      const auto entry = [&member, this](const char* name)
      { return entryFunctionName(*member.operation.type, name) + "(d, c" + member.operation.arguments + ")"; };
      const bool surrounds = !is_base && member.operation.type->has_surround;
      const auto steps =
         heapSteps(member.call.at("q"), surrounds ? entry("surround") : std::string(), member.collects_heaps ? "true" : "false");

      std::string tracking;
      if (is_base)
      {
         tracking = "         id = surface_id;\n";
      }
      else if (member.distance_only)
      {
         tracking =
            "         if (surface_tracking)\n         {\n            surface_slot_count = start;\n            id = (abs(c) < abs(d)) ? " +
            std::to_string(member.id) + ".0 : id;\n         }\n";
      }
      else
      {
         std::string weight = "0.0";  // cut faces keep the look of the shape being cut
         if (member.operation.type->has_weight)
         {
            weight = entry("weight");
         }
         else if (member.operation.type->mode == BooleanMode::Union)
         {
            weight = "((c < d) ? 1.0 : 0.0)";
         }
         tracking = "         if (surface_tracking)\n         {\n            id = trackMember(first, start, d, c, " + weight +
                    ", id);\n         }\n";
      }
      const auto nearer = is_base ? std::string() : std::string("if (c < d) ");
      const auto evaluate = "      {\n         int start = surface_slot_count;\n" + steps + tracking + "         " + nearer +
                            "shortening = found_shortening;\n      }\n";
      body += "   {\n";
      if (member.skip_distance.empty())
      {
         body += evaluate;
      }
      else
      {
         body +=
            "      c = " + member.skip_distance + ";\n      if (collecting || (c <= abs(d) + " + member.skip_margin + "))\n" + evaluate;
      }
      body += "      d = " + (is_base ? std::string("c") : entry("combine")) + ";\n";
      if (surrounds)
      {
         body += "      shortening = (d < c) ? heapShortening(d) : shortening;\n";
      }
      body += "   }\n";
   }
   return body + heaps_end + "   surface_id = id;\n";
}

std::string SceneCodeBuilder::heapedGroupLoop(const std::string& point, const std::string& up, const std::string& unit)
{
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
          "      if (!collecting && (i > 0) && ((flags & 1) != 0))\n"
          "      {\n"
          "         vec4 lo = PV[m + 2];\n"
          "         vec4 hi = PV[m + 3];\n"
          "         c = boxDistance(world_point, lo.xyz, hi.xyz) * lo.w;\n"
          "         evaluate = (c <= abs(d) + hi.w);\n"
          "      }\n"
          "      if (evaluate)\n"
          "      {\n"
          "         int start = surface_slot_count;\n" +
          heapSteps(
             "member_@NEXT@(int(r0.x), q, int(r0.y), int(r0.z), int(r0.w), int(r1.x))",
             "((i > 0) && operationSurround(int(r1.y), d, c, int(r1.z)))",
             "((flags & 4) != 0)"
          ) +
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
      return "normalize(mat3(" + world_to_object_code + ") * vec3(0.0, 0.0, 1.0))";
   }
   return vector3(glm::normalize(glm::mat3(world_to_object) * glm::vec3(0.0f, 0.0f, 1.0f)));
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
