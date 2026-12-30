#ifndef CODEVIEW_H
#define CODEVIEW_H

#include <TextEditor.h>

#include <string>
#include <vector>

#include "core/nodeedit.h"
#include "core/nodetype.h"

/// \brief the Creator's code field: a node's GLSL in colour, with suggestions while typing and errors at their lines.
class CodeView
{
public:
   CodeView();
   CodeView(const CodeView&) = delete;
   CodeView& operator=(const CodeView&) = delete;

   /// \brief draws the field and puts what the user typed into the node's code.
   void draw(NodeType& node, const std::vector<nodeedit::CompileMessage>& messages, const ImVec2& size);

   /// \brief shows a line (from 1) and puts the cursor there.
   void goTo(int line);

   /// \brief returns true when the last draw() had the keyboard, so its own undo and shortcuts apply.
   bool isFocused() const;

private:
   void suggest(TextEditor::AutoCompleteState& state) const;
   void markErrors(const std::vector<nodeedit::CompileMessage>& messages);
   void applyTheme();

   TextEditor _editor;
   std::string _source;                //!< the code last put into the field
   std::string _text;                  //!< the field's text, to notice typing
   std::string _marked;                //!< the messages shown as marks
   std::vector<std::string> _helpers;  //!< functions a node of this kind can call
   NodeKind _helpers_kind = NodeKind::Operation;
   std::vector<std::string> _parameters;
   bool _light = false;
   bool _themed = false;
   bool _focused = false;
};

#endif  // CODEVIEW_H
