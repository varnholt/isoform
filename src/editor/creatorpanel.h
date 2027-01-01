#ifndef CREATORPANEL_H
#define CREATORPANEL_H

#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "core/nodeedit.h"
#include "core/nodelibrary.h"
#include "editor/codeview.h"
#include "editor/editorcontext.h"
#include "editor/tilepicture.h"
#include "gpu/materialpreview.h"
#include "gpu/partpreview.h"

/// \brief the Creator: makes the user's own shapes and materials from ones that exist, with a form, the node's code and
/// a live picture.
///
/// A built-in node is never changed: saving writes a copy into the user's nodes folder, and saving again updates that
/// copy. A node whose code does not compile cannot be saved, as it would take every scene that uses it down.
class CreatorPanel
{
public:
   /// \brief what the editor has to do once no panel uses the library any more.
   struct Result
   {
      std::optional<NodeType> saved;  //!< to be added to the library
      std::string used_id;            //!< to be put into the scene: a new shape, or a material for the selection
      std::string removed_id;         //!< its file was deleted
   };

   /// \brief draws the panel while context.show_creator is set.
   Result draw(EditorContext& context);

   /// \brief returns true while a picture is being made, so the editor needs frames without input.
   bool isBusy() const;

   /// \brief returns true when the panel had the keyboard in the last draw(), so keys must not reach the scene.
   bool isFocused() const;

   bool hasUnsavedChanges() const;
   const std::string& name() const;

   /// \brief returns why the node cannot be saved now, empty when it can.
   std::string saveProblem() const;

   /// \brief saves the node as the Save button does. \return the saved node, or nothing when it failed; the panel says why
   std::optional<NodeType> save(EditorContext& context, bool as_copy = false);

   /// \brief takes the node back to how it was started or last saved.
   void dropChanges();

private:
   void start(const EditorContext& context, NodeKind kind, const std::string& id);
   void requestStart(const EditorContext& context, NodeKind kind, const std::string& id);
   void open(EditorContext& context);
   void drawContents(EditorContext& context, Result& result);
   void drawStart(EditorContext& context);
   void drawStartList(EditorContext& context);
   void drawDiscardPrompt(EditorContext& context);
   void drawForm(EditorContext& context);
   void drawParameters(EditorContext& context);
   void drawParameterMenu(int index);
   void drawAddParameter();
   void drawCreationSteps();
   void drawMessages();
   void drawActions(EditorContext& context, Result& result);
   void drawDeletePrompt(EditorContext& context, Result& result);
   void handleKeys(EditorContext& context, Result& result);
   void updatePicture(EditorContext& context);
   void drawPicture(float side);
   void keepForUndo();
   void stepBack(std::deque<NodeType>& from, std::deque<NodeType>& to);
   void setStatus(const std::string& text, bool is_error);

   NodeType _draft;
   std::string _text;         //!< the draft as a file, as of this frame
   std::string _source_name;  //!< the node the draft started from
   NodeType _kept;            //!< the draft when it was started or saved
   std::string _kept_text;
   std::string _status;
   std::string _status_for;  //!< the draft the status is about; it goes with the next change
   bool _status_is_error = false;

   std::deque<NodeType> _undo;
   std::deque<NodeType> _redo;
   NodeType _settled;  //!< the draft the next undo step returns to
   std::string _settled_text;
   std::string _seen_text;
   double _changed_at = 0.0;

   NodeKind _wanted_kind = NodeKind::Primitive;  //!< what the discard prompt asks about
   std::string _wanted_id;
   bool _ask_to_discard = false;
   bool _to_front = false;
   bool _focused = false;
   std::string _filter;

   std::string _new_name;  //!< the name being typed for a new or renamed parameter
   int _new_template = 0;

   CodeView _code;
   bool _show_code = false;  //!< switches to the code tab once

   PartPreview _shape_picture;
   TilePicture _shape_tile;
   MaterialPreview _material_picture;
   PreviewTurn _turn;
   bool _turn_changed = false;
   bool _pictures_ready = false;
   NodeLibrary _picture_library;  //!< the library plus the draft, as it was when the picture was started
   std::string _drawing;          //!< the draft being drawn, as a file; empty while nothing is
   std::string _drawn;            //!< the draft the last attempt was made for
   bool _picture_stale = false;   //!< the picture was not finished when the panel was hidden
   std::string _picture_note;
   std::string _problem;  //!< what is wrong with the form or the code's outline, before it is compiled
   std::vector<nodeedit::CompileMessage> _messages;
};

#endif  // CREATORPANEL_H
