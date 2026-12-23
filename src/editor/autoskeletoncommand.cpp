#include "editor/autoskeletoncommand.h"

#include <IconsFontAwesome6.h>

#include <chrono>
#include <cstdio>
#include <string>

#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/logwindow.h"
#include "editor/skeletonediting.h"
#include "gpu/skeletonfit.h"

namespace
{
constexpr float percent = 100.0f;

bool canConvert(const EditorContext& context)
{
   const SceneObject* object = context.document.scene().find(context.document.primary());
   return (context.sampler != nullptr) && (object != nullptr) && (object->kind != SceneObject::Kind::Light) &&
          (object->shape.type_id != "skeleton");
}

void convert(EditorContext& context)
{
   if (!canConvert(context))
   {
      return;
   }
   const int id = context.document.primary();
   std::string error;
   const auto start = std::chrono::steady_clock::now();
   const auto conversion = convertToSkeleton(*context.sampler, context.document.scene(), context.library, id, 0.0f, {}, error);
   if (!conversion)
   {
      context.log.add(LogWindow::Level::Error, "Convert to skeleton: " + error);
      return;
   }
   const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
   context.document.select(conversion->object_id);
   context.document.touch();
   // straight into posing: the balls show as handles
   context.active_tool = skeletonediting::edit_balls_tool_id;
   char text[256];
   std::snprintf(
      text,
      sizeof(text),
      "Converted to a skeleton of %zu balls in %.0f ms; it covers %.0f %% of the original, which is hidden next to it",
      conversion->fit.balls.size(),
      ms,
      percent * conversion->fit.overlap
   );
   context.log.add(LogWindow::Level::Info, text);
}
}  // namespace

namespace autoskeletoncommand
{
void addConvertToSkeleton(EditorExtensions& extensions)
{
   MenuItemExtension item;
   item.menu_path = "Edit/Convert to skeleton";
   item.icon = ICON_FA_PERSON;
   item.tooltip =
      "Fits a Skeleton shape (balls joined by tapered links, like ZSpheres) to the selected part or group, so it can be posed "
      "with Edit balls. The original stays, hidden, right above it in the Scene list.";
   item.show_in_toolbar = true;
   item.run = [](EditorContext& context) { convert(context); };
   item.is_enabled = [](const EditorContext& context) { return canConvert(context); };
   extensions.addMenuItem(std::move(item));
}
}  // namespace autoskeletoncommand
