#include "cli/pointtext.h"

#include <sstream>

std::optional<glm::vec3> parsePoint(const std::string& text)
{
   glm::vec3 point{0.0f};
   std::istringstream stream(text);
   char comma = 0;
   if (!(stream >> point.x >> comma >> point.y >> comma >> point.z))
   {
      return std::nullopt;
   }
   return point;
}

std::optional<std::vector<glm::vec3>> parsePointList(const std::string& text)
{
   std::vector<glm::vec3> points;
   std::istringstream list(text);
   std::string item;
   while (std::getline(list, item, ';'))
   {
      const auto point = parsePoint(item);
      if (!point)
      {
         return std::nullopt;
      }
      points.push_back(*point);
   }
   return points;
}

bool parseStroke(const std::string& text, std::vector<glm::vec3>& points)
{
   auto parsed = parsePointList(text);
   if (!parsed || (parsed->size() < 2))
   {
      return false;
   }
   points = std::move(*parsed);
   return true;
}
