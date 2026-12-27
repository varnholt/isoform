#include "core/stackrules.h"

#include <algorithm>

namespace
{
constexpr auto no_lift = -1;

bool isProfileShape(const SceneObject& object, const NodeLibrary& library)
{
   if (object.kind != SceneObject::Kind::Shape)
   {
      return false;
   }
   const auto* type = library.find(object.shape.type_id);
   return (type != nullptr) && (type->kind == NodeKind::Profile);
}

/// returns the stack index of the first lift, switched off or not, so the 2D/3D split does not jump when it is toggled
int liftIndex(const SceneObject& object, const NodeLibrary& library)
{
   for (auto i = 0u; i < object.modifiers.size(); ++i)
   {
      const auto* type = library.find(object.modifiers[i].type_id);
      if ((type != nullptr) && type->isLift())
      {
         return static_cast<int>(i);
      }
   }
   return no_lift;
}

bool works2d(const NodeType& type)
{
   return type.has_warp2d || type.has_adjust2d;
}

bool works3d(const NodeType& type)
{
   return type.has_warp || type.has_adjust || type.has_coordinates;
}
}  // namespace

StackSpace spaceAt(const SceneObject& object, const NodeLibrary& library, int position)
{
   if (!isProfileShape(object, library))
   {
      return StackSpace::Solid3d;
   }
   const auto lift = liftIndex(object, library);
   const auto top = (lift == no_lift) ? static_cast<int>(object.modifiers.size()) : lift;
   return (position <= top) ? StackSpace::Profile2d : StackSpace::Solid3d;
}

bool canInsertModifier(const SceneObject& object, const NodeLibrary& library, const NodeType& modifier, int position)
{
   if (modifier.kind != NodeKind::Modifier)
   {
      return false;
   }
   const auto size = static_cast<int>(object.modifiers.size());
   position = std::clamp(position, 0, size);

   if (modifier.isLift())
   {
      if (!isProfileShape(object, library) || (liftIndex(object, library) != no_lift))
      {
         return false;
      }
      // everything below the new lift stays 2D, everything above it becomes 3D
      for (auto i = 0; i < size; ++i)
      {
         const auto* type = library.find(object.modifiers[static_cast<std::size_t>(i)].type_id);
         if (type == nullptr)
         {
            continue;
         }
         if ((i < position) ? !works2d(*type) : !works3d(*type))
         {
            return false;
         }
      }
      return true;
   }

   return (spaceAt(object, library, position) == StackSpace::Profile2d) ? works2d(modifier) : works3d(modifier);
}

std::string stackProblem(const SceneObject& object, const NodeLibrary& library)
{
   const auto profile = isProfileShape(object, library);
   const auto lift = liftIndex(object, library);

   auto lift_count = 0;
   for (const auto& instance : object.modifiers)
   {
      const auto* type = library.find(instance.type_id);
      lift_count += ((type != nullptr) && type->isLift()) ? 1 : 0;
   }

   if (!profile && (lift_count > 0))
   {
      return "Extrude, Revolve and Sweep work on a 2D profile only; this object is already a solid.";
   }
   if (profile && (lift_count == 0))
   {
      return "A 2D profile needs an Extrude, Revolve or Sweep modifier to become a solid.";
   }
   if (lift_count > 1)
   {
      return "A 2D profile can only become a solid once; remove the extra Extrude, Revolve or Sweep modifier.";
   }
   if (profile && !object.modifiers[static_cast<std::size_t>(lift)].enabled)
   {
      return "The " + object.modifiers[static_cast<std::size_t>(lift)].type_id +
             " modifier is switched off, so the 2D profile does not become a solid.";
   }

   for (auto i = 0u; i < object.modifiers.size(); ++i)
   {
      const auto& instance = object.modifiers[i];
      const auto* type = library.find(instance.type_id);
      // unknown types are reported by the shader generator; switched-off modifiers do not take part
      if ((type == nullptr) || !instance.enabled || type->isLift())
      {
         continue;
      }
      const auto below_lift = profile && (static_cast<int>(i) < lift);
      if (below_lift && !works2d(*type))
      {
         return "\"" + type->name + "\" works on solids; move it above the " + object.modifiers[static_cast<std::size_t>(lift)].type_id +
                " modifier.";
      }
      if (!below_lift && !works3d(*type))
      {
         return "\"" + type->name + "\" works on 2D profiles; it belongs below an Extrude, Revolve or Sweep modifier.";
      }
   }
   return {};
}
