#include "editor/codeview.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <set>

#include "core/embeddedfiles.h"
#include "core/nodefile.h"
#include "editor/theme.h"

namespace
{
constexpr std::size_t indent_spaces = 3;
constexpr std::size_t max_suggestions = 40;

/// \brief GLSL with its own functions coloured as well.
const TextEditor::Language& glsl()
{
   static const TextEditor::Language language = []
   {
      auto copy = *TextEditor::LookupLanguage("GLSL");
      for (const auto name : nodeedit::glslFunctions())
      {
         copy.declarations.insert(std::string(name));
      }
      return copy;
   }();
   return language;
}

std::vector<std::string> helpersFor(NodeKind kind)
{
   auto names = nodefile::definedNames(embeddedText("shaders/sdf.glsl"));
   if (kind != NodeKind::Primitive)
   {
      names.merge(nodefile::definedNames(embeddedText("shaders/surface.glsl")));
   }
   return {names.begin(), names.end()};
}

/// \brief 0 when the word starts with the term, 1 when it holds it somewhere, 2 otherwise; capitals do not matter.
int rank(std::string_view word, std::string_view term)
{
   const auto same = [](char a, char b)
   { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); };
   const auto found = std::search(word.begin(), word.end(), term.begin(), term.end(), same);
   return (found == word.end()) ? 2 : ((found == word.begin()) ? 0 : 1);
}
}  // namespace

CodeView::CodeView()
{
   _editor.SetLanguage(&glsl());
   _editor.SetTabSize(indent_spaces);
   _editor.SetInsertSpacesOnTabs(true);
   _editor.SetShowWhitespacesEnabled(false);
   _editor.SetShowScrollbarMiniMapEnabled(false);
   _editor.SetLineFoldingEnabled(false);
   _editor.SetCompletePairedGlyphs(false);  // it doubles closing brackets that are typed fast
   TextEditor::AutoCompleteConfig suggestions;
   suggestions.callback = [this](TextEditor::AutoCompleteState& state) { suggest(state); };
   _editor.SetAutoCompleteConfig(&suggestions);
}

void CodeView::suggest(TextEditor::AutoCompleteState& state) const
{
   state.suggestions.clear();
   if (state.inNumber || state.inComment)
   {
      return;
   }
   const auto line = _editor.GetLineText(state.searchTermStart.line);
   const auto before = line.substr(0, std::min(static_cast<std::size_t>(state.searchTermStart.index), line.size()));
   std::vector<std::string> words;
   if (before.ends_with("info."))
   {
      words = {"position", "local", "normal"};
   }
   else if (!before.ends_with('.'))
   {
      // what is most likely meant comes first: the node's own words, then the helpers, then GLSL's functions
      words = _parameters;
      _editor.IterateIdentifiers([&words](const std::string& name) { words.push_back(name); });
      words.insert(words.end(), _helpers.begin(), _helpers.end());
      for (const auto name : nodeedit::glslFunctions())
      {
         words.emplace_back(name);
      }
      words.insert(words.end(), {"float", "vec2", "vec3", "vec4", "mat2", "mat3", "int", "bool", "return", "const"});
   }
   std::set<std::string> known{state.searchTerm};  // the half typed word is an identifier too
   for (const int wanted : {0, 1})
   {
      for (const auto& word : words)
      {
         if ((state.suggestions.size() < max_suggestions) && (rank(word, state.searchTerm) == wanted) && known.insert(word).second)
         {
            state.suggestions.push_back(word);
         }
      }
   }
}

void CodeView::applyTheme()
{
   if (_themed && (_light == theme::isLight()))
   {
      return;
   }
   _themed = true;
   _light = theme::isLight();
   auto palette = _light ? TextEditor::GetLightPalette() : TextEditor::GetDarkPalette();
   palette[static_cast<std::size_t>(TextEditor::Color::background)] = theme::color(theme::colors().field_background);
   _editor.SetPalette(palette);
}

void CodeView::markErrors(const std::vector<nodeedit::CompileMessage>& messages)
{
   std::string marked;
   for (const auto& message : messages)
   {
      marked += std::to_string(message.line) + message.text + "\n";
   }
   if (marked == _marked)
   {
      return;
   }
   _marked = marked;
   _editor.ClearMarkers();
   for (const auto& message : messages)
   {
      if (message.line > 0)
      {
         constexpr float line_alpha = 0.15f;
         _editor.AddMarker(
            static_cast<std::size_t>(message.line - 1),
            theme::color(theme::colors().danger),
            theme::color(theme::colors().danger, line_alpha),
            message.text,
            message.text
         );
      }
   }
}

void CodeView::draw(NodeType& node, const std::vector<nodeedit::CompileMessage>& messages, const ImVec2& size)
{
   applyTheme();
   if (_helpers.empty() || (_helpers_kind != node.kind))
   {
      _helpers_kind = node.kind;
      _helpers = helpersFor(node.kind);
   }
   _parameters.clear();
   for (const auto& spec : node.parameters)
   {
      _parameters.push_back(spec.name);
   }
   if (node.code != _source)
   {
      _source = node.code;
      _editor.SetText(_source);
      _text = _editor.GetText();
      _marked.clear();
   }
   markErrors(messages);
   ImGui::PushFont(theme::codeFont());
   _editor.Render("##code", size);
   ImGui::PopFont();
   _focused = ImGui::IsItemFocused() || ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
   if (auto text = _editor.GetText(); text != _text)
   {
      _text = std::move(text);
      _source = _text;
      node.code = _text;
   }
}

void CodeView::goTo(int line)
{
   const auto index = static_cast<std::size_t>(std::max(line - 1, 0));
   _editor.SetCursor({index, 0});
   _editor.ScrollToLine(index);
   _editor.SetFocus();
}

bool CodeView::isFocused() const
{
   return _focused;
}
