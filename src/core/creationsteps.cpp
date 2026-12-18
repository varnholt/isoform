#include "core/creationsteps.h"

#include <array>
#include <optional>
#include <utility>

namespace
{
constexpr std::string_view whitespace = " \t";

struct KindName
{
   std::string_view keyword;
   CreationStepKind kind;
   const char* label;
};

constexpr std::array kinds{
   KindName{"base", CreationStepKind::Base, "Base"},
   KindName{"radius", CreationStepKind::Radius, "Radius"},
   KindName{"diameter", CreationStepKind::Diameter, "Diameter"},
   KindName{"ring", CreationStepKind::Ring, "Ring"},
   KindName{"height", CreationStepKind::Height, "Height"},
   KindName{"length", CreationStepKind::Length, "Length"},
};

std::string_view trim(std::string_view text)
{
   const auto first = text.find_first_not_of(whitespace);
   if (first == std::string_view::npos)
   {
      return {};
   }
   return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
}

std::optional<CreationStepKind> parseKind(std::string_view keyword)
{
   for (const auto& entry : kinds)
   {
      if (entry.keyword == keyword)
      {
         return entry.kind;
      }
   }
   return std::nullopt;
}

/// parses "a/b/size.x" into parameter targets
bool parseTargets(
   std::string_view text,
   const std::vector<ParameterSpec>& parameters,
   std::vector<ParameterTarget>& targets,
   std::string& error
)
{
   while (true)
   {
      const auto slash = text.find('/');
      const auto item = trim(text.substr(0, slash));
      const auto dot = item.find('.');
      const auto name = item.substr(0, dot);
      ParameterTarget target;
      for (auto i = 0u; i < parameters.size(); ++i)
      {
         if (parameters[i].name == name)
         {
            target.parameter = static_cast<int>(i);
         }
      }
      if (target.parameter < 0)
      {
         error = "@create names an unknown parameter '" + std::string(name) + "'";
         return false;
      }
      const auto& spec = parameters[static_cast<std::size_t>(target.parameter)];
      if (dot != std::string_view::npos)
      {
         const auto component = item.substr(dot + 1);
         target.component = (component == "x") ? 0 : ((component == "y") ? 1 : ((component == "z") ? 2 : -1));
      }
      if ((target.component < 0) || (target.component >= componentCount(spec.type)))
      {
         error = "@create names a component '" + std::string(item) + "' the parameter does not have";
         return false;
      }
      if (spec.unit != ParameterUnit::Length)
      {
         error = "@create can only fill lengths, '" + spec.name + "' is not one";
         return false;
      }
      targets.push_back(target);
      if (slash == std::string_view::npos)
      {
         return true;
      }
      text = text.substr(slash + 1);
   }
}

bool checkOrder(const std::vector<CreationStep>& steps, std::string& error)
{
   if (steps.empty())
   {
      error = "@create needs at least one step";
      return false;
   }
   const CreationStepKind first = steps.front().kind;
   if ((first != CreationStepKind::Base) && (first != CreationStepKind::Radius) && (first != CreationStepKind::Diameter))
   {
      error = "@create must start with base, radius or diameter: the first step is a drag on the floor";
      return false;
   }
   auto has_radius = false;
   for (auto i = 0u; i < steps.size(); ++i)
   {
      if ((i > 0) && (steps[i].kind == CreationStepKind::Base))
      {
         error = "@create: base can only be the first step";
         return false;
      }
      if ((steps[i].kind == CreationStepKind::Ring) && !has_radius)
      {
         error = "@create: ring needs a radius step before it";
         return false;
      }
      has_radius = has_radius || (steps[i].kind == CreationStepKind::Radius);
   }
   return true;
}
}  // namespace

bool parseCreationSteps(
   std::string_view text,
   const std::vector<ParameterSpec>& parameters,
   std::vector<CreationStep>& steps,
   std::string& error
)
{
   steps.clear();
   text = trim(text);
   while (!text.empty())
   {
      const auto open = text.find('(');
      const auto close = text.find(')');
      if ((open == std::string_view::npos) || (close == std::string_view::npos) || (close < open))
      {
         error = "@create steps look like height(name), found '" + std::string(text) + "'";
         return false;
      }
      const auto kind = parseKind(trim(text.substr(0, open)));
      if (!kind)
      {
         error = "unknown @create step '" + std::string(trim(text.substr(0, open))) +
                 "' (expected base, radius, diameter, ring, height or length)";
         return false;
      }
      CreationStep step;
      step.kind = *kind;
      const auto arguments = text.substr(open + 1, close - open - 1);
      const auto comma = arguments.find(',');
      const bool wants_two = (step.kind == CreationStepKind::Base);
      if (wants_two != (comma != std::string_view::npos))
      {
         error = wants_two ? "@create: base needs two values, base(width, depth)" : "@create: only base takes two values";
         return false;
      }
      if (!parseTargets(arguments.substr(0, comma), parameters, step.targets, error))
      {
         return false;
      }
      if (wants_two && !parseTargets(arguments.substr(comma + 1), parameters, step.second_targets, error))
      {
         return false;
      }
      steps.push_back(std::move(step));
      text = trim(text.substr(close + 1));
   }
   return checkOrder(steps, error);
}

const char* creationStepName(CreationStepKind kind)
{
   for (const auto& entry : kinds)
   {
      if (entry.kind == kind)
      {
         return entry.label;
      }
   }
   return "";
}
