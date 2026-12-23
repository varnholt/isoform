#include "editor/shadowboxediting.h"

#include <IconsFontAwesome6.h>
#include <imgui.h>

#include <cfloat>

#include "core/shadowbox.h"
#include "editor/outlineediting.h"
#include "editor/scenecommands.h"
#include "editor/widgets.h"

namespace
{
struct SilhouetteChoice
{
   shadowbox::View view;
   const char* label;
   const char* tip;
};

constexpr SilhouetteChoice choices[] = {
   {shadowbox::View::Front, "Front", "Draw the front silhouette: switch to the Front view (F) to see it flat"},
   {shadowbox::View::Side, "Side", "Draw the side silhouette: switch to the Left view (L) to see it flat"},
   {shadowbox::View::Top, "Top", "Draw the top silhouette: switch to the Top view (T) to see it flat"},
};

void fitDepthsButton(EditorContext& context, SceneObject& group)
{
   if (ImGui::Button(ICON_FA_ARROWS_LEFT_RIGHT_TO_LINE "  Fit depths", {-FLT_MIN, 0}))
   {
      shadowbox::fitDepths(group, context.library);
      context.document.touch();
   }
   widgets::tooltip(
      "Make each silhouette's extrusion reach just past the other two. Needed after a silhouette grew a lot; "
      "otherwise the shape looks cut off flat where nobody drew a cut."
   );
}
}  // namespace

namespace shadowboxediting
{
void drawGroupSection(EditorContext& context, SceneObject& object)
{
   if (!shadowbox::isShadowBox(object))
   {
      return;
   }
   widgets::sectionHeading("ShadowBox");
   ImGui::TextWrapped("The shape seen from the front, the side and the top is each silhouette. Pick one to draw it.");
   const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
   const float width = (ImGui::GetContentRegionAvail().x - 2.0f * spacing) / 3.0f;
   for (const auto& choice : choices)
   {
      if (&choice != &choices[0])
      {
         ImGui::SameLine(0, spacing);
      }
      if (ImGui::Button(choice.label, {width, 0}))
      {
         // switching silhouettes is a good moment to refit, so the one drawn last is not cut off
         shadowbox::fitDepths(object, context.library);
         context.document.touch();
         context.document.select(shadowbox::silhouette(object, choice.view)->id);
         context.outline_point = -1;
         context.active_tool = outlineediting::edit_points_tool_id;
         return;
      }
      widgets::tooltip(choice.tip);
   }
   fitDepthsButton(context, object);
}

void drawSilhouetteNote(EditorContext& context, const SceneObject& object)
{
   SceneObject* group = context.document.scene().parentOf(object.id);
   if ((group == nullptr) || !shadowbox::isShadowBox(*group))
   {
      return;
   }
   for (const auto& choice : choices)
   {
      if (shadowbox::silhouette(*group, choice.view)->id == object.id)
      {
         widgets::sectionHeading("ShadowBox silhouette");
         ImGui::TextWrapped("%s.", choice.tip);
      }
   }
   fitDepthsButton(context, *group);
}
}  // namespace shadowboxediting
