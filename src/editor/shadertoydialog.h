#ifndef SHADERTOYDIALOG_H
#define SHADERTOYDIALOG_H

#include <string>

#include "core/shadertoyexport.h"
#include "editor/editorcontext.h"
#include "editor/orbitcamera.h"

/// \brief Export > Shadertoy: camera and render options, a preview of the code, copy and save.
class ShadertoyDialog
{
public:
   /// \brief opens the dialog with the scene's saved picture camera, or without one the camera of the current view.
   void open(const OrbitCamera& camera, const Scene& scene);

   /// \brief draws the dialog when it is open.
   /// \param top where the work area under the toolbar starts, in pixels below the menu bar
   void draw(EditorContext& context, float top);

private:
   /// \brief looks from where the viewport looked when the dialog opened.
   void useView();
   void regenerate(const EditorContext& context);

   bool _open = false;
   bool _request_focus = false;
   OrbitCamera _view;  //!< the viewport's camera when the dialog opened
   ShadertoyOptions _options;
   bool _path_traced = false;
   std::string _code;        //!< the Image tab, or Buffer A when path traced
   std::string _image_code;  //!< the Image tab when path traced
   int _code_revision = -1;
   bool _code_has_all_boxes = false;  //!< made once every object was measured; until then it is made again
   std::string _status;
};

#endif  // SHADERTOYDIALOG_H
