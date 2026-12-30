#pragma once
#include <glm/vec3.hpp>
#include <optional>
#include <string>
#include <vector>

/// \brief reads a point written as "x,y,z".
std::optional<glm::vec3> parsePoint(const std::string& text);

/// \brief reads points written as "x,y,z;x,y,z;...", as the stroke options take them; nothing if one is not a point.
std::optional<std::vector<glm::vec3>> parsePointList(const std::string& text);

/// \brief reads a stroke written as "x,y,z;x,y,z;...": false unless it has a start and an end.
bool parseStroke(const std::string& text, std::vector<glm::vec3>& points);

/// \brief reads outline points written as "a,b[,rounding];a,b[,rounding];..."; without a rounding a point is a sharp corner.
std::optional<std::vector<glm::vec3>> parseOutline(const std::string& text);
