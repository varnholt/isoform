#include "cli/pointtext.h"

#include <cstdlib>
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

std::optional<std::vector<glm::vec3>> parseOutline(const std::string& text)
{
   std::vector<glm::vec3> points;
   std::istringstream list(text);
   std::string item;
   while (std::getline(list, item, ';'))
   {
      if (item.find_first_not_of(" \t") == std::string::npos)
      {
         continue;
      }
      std::istringstream fields(item);
      std::string field;
      std::vector<float> numbers;
      while (std::getline(fields, field, ','))
      {
         char* end = nullptr;
         numbers.push_back(std::strtof(field.c_str(), &end));
         if ((end == field.c_str()) || (field.find_first_not_of(" \t", static_cast<std::size_t>(end - field.c_str())) != std::string::npos))
         {
            return std::nullopt;
         }
      }
      if ((numbers.size() < 2) || (numbers.size() > 3))
      {
         return std::nullopt;
      }
      points.emplace_back(numbers[0], numbers[1], (numbers.size() == 3) ? numbers[2] : 0.0f);
   }
   return points;
}
