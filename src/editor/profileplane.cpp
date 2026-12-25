#include "editor/profileplane.h"

#include <imgui.h>

#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/mat4x4.hpp>

#include "editor/theme.h"
#include "editor/widgets.h"

namespace
{
constexpr float aligned_cosine = 0.999f;

// X first, then Y, then Z
void applyRotation(glm::mat4& rotation, const glm::vec3& rotation_degrees)
{
   rotation = glm::rotate(rotation, glm::radians(rotation_degrees.z), glm::vec3(0.0f, 0.0f, 1.0f));
   rotation = glm::rotate(rotation, glm::radians(rotation_degrees.y), glm::vec3(0.0f, 1.0f, 0.0f));
   rotation = glm::rotate(rotation, glm::radians(rotation_degrees.x), glm::vec3(1.0f, 0.0f, 0.0f));
}

struct Choice
{
   profileplane::Plane plane;
   const char* name;
   const char* tooltip;
};

constexpr Choice choices[] = {
   {profileplane::Plane::XY, "XY", "Flat on the ground, as the Top view shows it; Extrude grows up"},
   {profileplane::Plane::XZ, "XZ", "Upright, as the Front view shows it; Extrude grows towards the viewer (-Y)"},
   {profileplane::Plane::YZ, "YZ", "Upright, as the Left view shows it; Extrude grows towards the viewer (-X)"},
};
}  // namespace

namespace profileplane
{
glm::vec3 rotationFor(Plane plane)
{
   switch (plane)
   {
      case Plane::XZ:
         return {90.0f, 0.0f, 0.0f};
      case Plane::YZ:
         return {90.0f, 0.0f, -90.0f};
      case Plane::XY:
      case Plane::Custom:
         break;
   }
   return glm::vec3(0.0f);
}

glm::mat3 basisFor(Plane plane)
{
   glm::mat4 rotation(1.0f);
   applyRotation(rotation, rotationFor(plane));
   return glm::mat3(rotation);
}

Plane planeOf(const glm::vec3& rotation_degrees)
{
   glm::mat4 rotation(1.0f);
   applyRotation(rotation, rotation_degrees);
   const glm::vec3 face = glm::abs(glm::vec3(rotation * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f)));
   if (face.z > aligned_cosine)
   {
      return Plane::XY;
   }
   if (face.y > aligned_cosine)
   {
      return Plane::XZ;
   }
   return (face.x > aligned_cosine) ? Plane::YZ : Plane::Custom;
}

bool drawChoice(const char* label, Plane& plane)
{
   bool clicked = false;
   ImGui::PushID(label);
   widgets::rowLabel(label);
   for (const Choice& choice : choices)
   {
      if (&choice != &choices[0])
      {
         ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
      }
      const bool active = (plane == choice.plane);
      ImGui::PushStyleColor(ImGuiCol_Button, active ? theme::colors().accent : theme::colors().field_background);
      ImGui::PushStyleColor(ImGuiCol_Text, active ? theme::colors().text : theme::colors().text_dim);
      if (ImGui::Button(choice.name))
      {
         plane = choice.plane;
         clicked = true;
      }
      ImGui::PopStyleColor(2);
      widgets::tooltip(choice.tooltip);
   }
   ImGui::PopID();
   return clicked;
}
}  // namespace profileplane
