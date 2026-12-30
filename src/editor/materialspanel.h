#ifndef MATERIALSPANEL_H
#define MATERIALSPANEL_H

#include <set>
#include <string>

#include "editor/editorcontext.h"
#include "gpu/materialpreview.h"

/// \brief drag-and-drop payload type of a material tile: the material node id, dropped on a shape.
constexpr const char* material_payload = "material_node";

/// \brief every material as a live preview ball; drag one onto a shape, or click it to give it to the selection.
///
/// Holding Shift adds the material as a new layer on the edges instead of replacing the base look, so worn
/// paint or bare metal edges take one gesture.
class MaterialsPanel
{
public:
   /// \brief draws the panel's window.
   void draw(EditorContext& context);

   void prepareThumbnails(EditorContext& context);
   bool materialOption(const NodeType& material, bool selected = false) const;

private:
   int _thumbnail_frame = -1;
   void renderMissingPreview(EditorContext& context);
   bool materialTile(const NodeType& material, float width);
   void applyToSelection(EditorContext& context, const NodeType& material);

   MaterialPreview _preview;
   bool _initialized = false;
   int _library_revision = -1;
   std::string _library_key;       //!< material ids the previews were rendered for; a change renders them again
   std::set<std::string> _failed;  //!< materials whose ball did not render, so they are not retried every frame
};

/// \brief inside an open drag-and-drop target: takes a dragged material and gives it to an object on drop.
///
/// Shift at the moment of the drop adds the material on the edges instead of replacing the base.
/// \param object_id the object under the mouse, or -1
/// \param draw_rect let ImGui outline the target item, e.g. a row; the viewport highlights the object itself
/// \return true while a material is dragged over the target, so the caller can highlight the object
bool acceptMaterialDrop(EditorContext& context, int object_id, bool draw_rect);

#endif  // MATERIALSPANEL_H
