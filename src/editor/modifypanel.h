#ifndef MODIFYPANEL_H
#define MODIFYPANEL_H

#include <string>

#include "editor/editorcontext.h"
#include "editor/materialspanel.h"

/// \brief the Properties panel: the settings of whatever is selected.
///
/// An object has up to three pages: Shape (how it combines, its sizes, where it stands), Modifiers (the stack, last one
/// on top, and the values of the selected one) and Material. A light has one page. With no object selected it shows
/// the sky, the water or the final picture when picked in the Scene list, and otherwise how to go on.
class ModifyPanel
{
public:
   explicit ModifyPanel(MaterialsPanel& materials) : _materials(materials)
   {
   }
   /// \brief draws the panel's window.
   void draw(EditorContext& context);

private:
   void drawToolOptions(EditorContext& context);
   void drawStackProblem(EditorContext& context, const SceneObject& object);
   void drawName(EditorContext& context, SceneObject& object);
   void drawLight(EditorContext& context, SceneObject& object);
   void drawPages(EditorContext& context, SceneObject& object);
   void drawWithoutSelection(EditorContext& context);
   void drawShapeValues(EditorContext& context, SceneObject& object);
   /// \brief how path traced pictures of the scene are finished.
   void drawPictureSettings(EditorContext& context);

   /// \brief the scene's sky.
   void drawSky(EditorContext& context);
   /// \brief the scene's water.
   void drawWater(EditorContext& context);
   void drawOperation(EditorContext& context, SceneObject& object);
   void drawModifierList(EditorContext& context, SceneObject& object);
   void drawStack(EditorContext& context, SceneObject& object);
   void drawStackEntryValues(EditorContext& context, SceneObject& object);
   void drawTransform(EditorContext& context, SceneObject& object);
   void drawDropToGround(EditorContext& context);
   /// \brief the Add wear list: ready-made layers that make the shape look used.
   void drawAddWear(EditorContext& context, SceneObject& object);
   /// \brief the button that gives the inside of a hollow coil a material of its own; draws nothing for other shapes.
   void drawLineInside(EditorContext& context, SceneObject& object);
   void drawMaterial(EditorContext& context, SceneObject& object);
   void drawVolume(EditorContext& context, SceneObject& object);
   bool drawValues(EditorContext& context, NodeInstance& instance);
   void drawBump(EditorContext& context, MaterialLayer& layer);
   bool drawPatternCombo(EditorContext& context, const NodeType* current, NodeInstance& choice);
   void drawDisplacementPattern(EditorContext& context, NodeInstance& modifier);
   void drawLayerSpace(EditorContext& context, MaterialLayer& layer);
   std::string layerLabel(const EditorContext& context, const MaterialLayer& layer, bool is_base) const;

   void drawPreview(EditorContext& context, const SceneObject& object);
   MaterialsPanel& _materials;
   LayerPreview _ball;
   int _ball_revision = -1, _ball_generation = -1, _ball_object = -1;
   unsigned int _ball_texture = 0;
   bool _ball_pending = false;
   float _yaw = 0, _pitch = 0;
   std::string _image_path, _image_error;
   int _object_id = -1;
   int _stack_index = -1;      //!< selected stack entry: -1 is the base, otherwise an index into the modifiers
   int _layer_index = 0;       //!< selected material layer: 0 is the base
   int _volume_object = -1;    //!< the sculpt object whose detail field shows
   float _volume_cell = 0.0f;  //!< the detail (cell size) being typed in before Resample
};

#endif  // MODIFYPANEL_H
