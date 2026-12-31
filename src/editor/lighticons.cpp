#include "editor/lighticons.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <glm/trigonometric.hpp>

#include "core/scene.h"
#include "editor/editorcontext.h"
#include "editor/orbitcamera.h"
#include "editor/theme.h"
#include "editor/viewportoverlay.h"

void lighticons::draw(EditorContext& context, const OrbitCamera& camera, const glm::vec2& origin, const glm::vec2& size)
{
   // Lights show as icons where they stand, with a line for the way they shine, as in 3ds Max. Clicking an
   // icon selects the light; W and E then move and aim it with the gizmo.
   const Scene& scene = context.document.scene();
   const ViewportCamera view = camera.viewportCamera(size.x / size.y);
   const glm::mat4 to_clip = view.projection * view.view;
   ImDrawList* draw = ImGui::GetWindowDrawList();
   const float half_size = theme::px(24.0f);

   const auto project = [&](const glm::vec3& p, ImVec2& screen)
   {
      const auto at = viewportoverlay::worldToScreen(to_clip, origin, size, p);
      if (!at.has_value())
      {
         return false;
      }
      screen = ImVec2{at->x, at->y};
      return (screen.x > origin.x - half_size) && (screen.x < origin.x + size.x + half_size) && (screen.y > origin.y - half_size) &&
             (screen.y < origin.y + size.y + half_size);
   };

   for (const SceneObject* light : viewportoverlay::visibleLights(scene))
   {
      const glm::mat4 world = scene.worldMatrix(light->id);
      const glm::vec3 position(world[3]);
      ImVec2 at;
      if (!project(position, at))
      {
         continue;
      }
      const bool selected = context.document.isSelected(light->id);
      const ImU32 color = theme::color(selected ? theme::colors().accent : theme::colors().warning);
      const char* icon = (light->light.type == LightType::Directional) ? ICON_FA_SUN
                         : (light->light.type == LightType::Point)     ? ICON_FA_LIGHTBULB
                                                                       : ICON_FA_BULLSEYE;

      if (light->light.type != LightType::Point)
      {
         const glm::vec3 direction = glm::normalize(glm::vec3(world * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));
         const float length = (light->light.type == LightType::Spot) ? std::min(light->light.range * 0.35f, 600.0f) : 400.0f;
         ImVec2 end;
         if (project(position + direction * length, end))
         {
            draw->AddLine(at, end, theme::color(theme::colors().warning, 0.7f), theme::px(1.5f));
            draw->AddCircleFilled(end, theme::px(2.5f), color);
         }
         if (light->light.type == LightType::Spot)
         {
            // the cone edge, so the spot's spread shows while it is aimed
            const float spread = glm::radians(light->light.falloff_degrees);
            const glm::vec3 side = glm::normalize(glm::cross(direction, glm::vec3(0.0f, 0.0f, 1.0f)));
            const glm::vec3 other = glm::normalize(glm::cross(side, direction));
            for (const glm::vec3& around : {side, other, -side, -other})
            {
               ImVec2 edge;
               const glm::vec3 point = position + direction * length + around * std::tan(spread) * length;
               if (project(point, edge))
               {
                  draw->AddLine(at, edge, theme::color(theme::colors().warning, 0.25f), theme::px(1.0f));
               }
            }
         }
      }
      else
      {
         draw->AddCircle(at, theme::px(9.0f), theme::color(theme::colors().warning, 0.35f), 0, theme::px(1.0f));
      }

      ImGui::SetCursorScreenPos({at.x - half_size * 0.5f, at.y - half_size * 0.5f});
      ImGui::PushID(light->id);
      ImGui::InvisibleButton("##light_icon", {half_size, half_size});
      const bool hovered = ImGui::IsItemHovered();
      if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
      {
         if (ImGui::GetIO().KeyCtrl)
         {
            context.document.toggleSelected(light->id);
         }
         else
         {
            context.document.select(light->id);
         }
      }
      if (hovered)
      {
         context.hint = "Light: click to select | W moves it, E aims it | change it in the Properties panel";
      }
      // the icon is larger than text size, so it reads at a glance
      ImFont* font = ImGui::GetFont();
      const float icon_size = ImGui::GetFontSize() * 1.7f;
      const ImVec2 text_size = font->CalcTextSizeA(icon_size, FLT_MAX, 0.0f, icon);
      draw->AddText(
         font,
         icon_size,
         {at.x - text_size.x * 0.5f, at.y - text_size.y * 0.5f},
         hovered || selected ? theme::color(theme::colors().text) : color,
         icon
      );
      if (selected || hovered)
      {
         draw->AddText(
            {at.x + half_size * 0.6f, at.y - ImGui::GetTextLineHeight() * 0.5f}, theme::color(theme::colors().text), light->name.c_str()
         );
      }
      ImGui::PopID();
   }
}
