// The asset module's editor entry point: Export > Textured asset opens the Retopology panel, whose mesh the
// asset is made from; its "Export textured asset..." button unwraps, bakes and saves the .glb or .obj.
#include <IconsFontAwesome6.h>

#include "editor/editorcontext.h"
#include "editor/editorextensions.h"

void registerAssetExtensions(EditorExtensions& extensions)
{
   MenuItemExtension item;
   item.menu_path = "Export/Textured asset (glTF, OBJ)...";
   item.icon = ICON_FA_CUBE;
   item.tooltip =
      "Make a game asset of the selected part: build its mesh in the Retopology panel, then press Export textured "
      "asset there";
   item.run = [](EditorContext& context)
   {
      context.show_retopology = true;
      context.log.add(LogWindow::Level::Info, "Textured asset: press Generate in the Retopology panel, then Export textured asset.");
   };
   extensions.addMenuItem(std::move(item));
}
