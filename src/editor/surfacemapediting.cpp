#include "editor/surfacemapediting.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>
// ImGuizmo needs imgui.h first
#include <ImGuizmo.h>
#include <glm/gtc/type_ptr.hpp>

#include <array>
#include <utility>

#include "core/surfacemap.h"
#include "editor/widgets.h"

namespace
{
constexpr ImU32 gizmo_box_color = IM_COL32(255, 210, 30, 220);
constexpr float gizmo_box_thickness = 1.5f;

// the Surface Map whose gizmo is edited, or nothing when there is none (any more)
std::pair<NodeInstance*, const NodeType*> editedMap(EditorContext& context, SceneObject*& object)
{
   object = context.document.scene().find(context.document.primary());
   const int index = context.surface_map_gizmo;
   if ((object == nullptr) || (index < 0) || (static_cast<std::size_t>(index) >= object->modifiers.size()))
   {
      return {nullptr, nullptr};
   }
   NodeInstance& map = object->modifiers[static_cast<std::size_t>(index)];
   const NodeType* type = context.library.find(map.type_id);
   if ((type == nullptr) || !surfacemap::isSurfaceMap(*type))
   {
      return {nullptr, nullptr};
   }
   return {&map, type};
}

// the gizmo's twelve edges, projected into the viewport
void drawBox(const glm::mat4& world, const ViewportCamera& camera, const glm::vec2& origin, const glm::vec2& size)
{
   const glm::mat4 to_clip = camera.projection * camera.view * world;
   std::array<ImVec2, 8> corners{};
   for (int corner = 0; corner < 8; ++corner)
   {
      const glm::vec4 clip =
         to_clip *
         glm::vec4(((corner & 1) != 0) ? 1.0f : -1.0f, ((corner & 2) != 0) ? 1.0f : -1.0f, ((corner & 4) != 0) ? 1.0f : -1.0f, 1.0f);
      if (clip.w <= 0.0f)
      {
         return;  // a corner behind the eye: the box is too close to draw
      }
      const glm::vec2 ndc = glm::vec2(clip) / clip.w;
      corners[static_cast<std::size_t>(corner)] = {
         origin.x + ((ndc.x + 1.0f) * 0.5f * size.x), origin.y + ((1.0f - ndc.y) * 0.5f * size.y)
      };
   }
   ImDrawList* draw = ImGui::GetWindowDrawList();
   for (int corner = 0; corner < 8; ++corner)
   {
      for (const int axis : {1, 2, 4})
      {
         if ((corner & axis) == 0)
         {
            draw->AddLine(
               corners[static_cast<std::size_t>(corner)],
               corners[static_cast<std::size_t>(corner | axis)],
               gizmo_box_color,
               gizmo_box_thickness
            );
         }
      }
   }
}
}  // namespace

namespace surfacemapediting
{
void fitToObject(EditorContext& context, const SceneObject& object, NodeInstance& map)
{
   const NodeType* type = context.library.find(map.type_id);
   if ((type == nullptr) || !surfacemap::isSurfaceMap(*type) || (context.scene_bounds == nullptr))
   {
      return;
   }
   const auto world_box = context.scene_bounds->boundsOf(object.id);
   if (world_box)
   {
      surfacemap::fitGizmo(*type, map, surfacemap::boxInObjectSpace(*world_box, context.document.scene().worldMatrix(object.id)));
   }
}

void drawSection(EditorContext& context, SceneObject& object, int modifier_index)
{
   NodeInstance& map = object.modifiers[static_cast<std::size_t>(modifier_index)];
   const NodeType* type = context.library.find(map.type_id);
   if ((type == nullptr) || !surfacemap::isSurfaceMap(*type))
   {
      return;
   }
   const bool gizmo_used = surfacemap::usesGizmo(surfacemap::modeOf(*type, map));
   bool editing = (context.surface_map_gizmo == modifier_index) && gizmo_used;
   ImGui::BeginDisabled(!gizmo_used);
   if (ImGui::Checkbox(ICON_FA_CUBE "  Edit gizmo", &editing))
   {
      context.surface_map_gizmo = editing ? modifier_index : -1;
   }
   ImGui::EndDisabled();
   widgets::tooltip(
      gizmo_used ? "Move, Rotate and Scale act on the mapping's gizmo instead of the object; the pattern follows while you drag"
                 : "From shape and Along skeleton limb follow the shape's own parts; they have no gizmo"
   );
   if (!editing && (context.surface_map_gizmo == modifier_index))
   {
      context.surface_map_gizmo = -1;
   }
   ImGui::SameLine();
   if (ImGui::Button(ICON_FA_EXPAND "  Fit to shape"))
   {
      fitToObject(context, object, map);
      context.document.touch();
   }
   widgets::tooltip("Put the gizmo around the shape, unturned");
}

bool drawGizmo(EditorContext& context, const ViewportCamera& camera, const glm::vec2& origin, const glm::vec2& size, bool& hovered)
{
   SceneObject* object = nullptr;
   const auto [map, type] = editedMap(context, object);
   if ((map == nullptr) || !surfacemap::usesGizmo(surfacemap::modeOf(*type, *map)))
   {
      context.surface_map_gizmo = -1;
      return false;
   }
   const glm::mat4 object_world = context.document.scene().worldMatrix(object->id);
   glm::mat4 world = object_world * surfacemap::gizmoMatrix(*type, *map);
   drawBox(world, camera, origin, size);
   ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
   if (context.tool == Tool::Rotate)
   {
      operation = ImGuizmo::ROTATE;
   }
   else if (context.tool == Tool::Scale)
   {
      operation = ImGuizmo::SCALE;
   }
   if (ImGuizmo::Manipulate(
          glm::value_ptr(camera.view), glm::value_ptr(camera.projection), operation, ImGuizmo::LOCAL, glm::value_ptr(world)
       ))
   {
      surfacemap::setGizmoMatrix(*type, *map, glm::inverse(object_world) * world);
      context.document.touch();
   }
   if (ImGuizmo::IsOver() || ImGuizmo::IsUsing())
   {
      context.hint = "Drag to move, turn or scale the Surface Map's gizmo | Edit gizmo in the Properties panel ends it";
   }
   hovered = ImGuizmo::IsOver();
   return true;
}
}  // namespace surfacemapediting
