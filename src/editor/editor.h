#ifndef EDITOR_H
#define EDITOR_H

#include <filesystem>
#include <optional>
#include <string>

#include "core/nodelibrary.h"
#include "editor/aboutwindow.h"
#include "editor/commands.h"
#include "editor/createpanel.h"
#include "editor/creatorpanel.h"
#include "editor/document.h"
#include "editor/editorcontext.h"
#include "editor/editorextensions.h"
#include "editor/finder.h"
#include "editor/howtoguide.h"
#include "editor/howtopage.h"
#include "editor/librarypanel.h"
#include "editor/logwindow.h"
#include "editor/mainmenu.h"
#include "editor/materialspanel.h"
#include "editor/modifypanel.h"
#include "editor/outlinerpanel.h"
#include "editor/partpictures.h"
#include "editor/printdialog.h"
#include "editor/retopologypanel.h"
#include "editor/settings.h"
#include "editor/shadertoydialog.h"
#include "editor/shortcutswindow.h"
#include "editor/statusbar.h"
#include "editor/stlexportdialog.h"
#include "editor/toolbar.h"
#include "editor/userpartdialog.h"
#include "editor/viewportpanel.h"
#include "gpu/scenebounds.h"
#include "gpu/volumesampler.h"

struct GLFWwindow;

/// \brief the whole editor: owns the document, the node library, the panels and the dialogs, and runs commands.
class Editor
{
public:
   /// \brief loads the settings and the node library (built-in nodes, then the user's nodes folder).
   Editor();

   /// \brief creates the GPU parts; needs the window's OpenGL context to be current. Failures go to the log.
   void initialize(GLFWwindow* window);

   /// \brief returns the preferences, e.g. for the window size.
   Settings& settings();

   /// \brief returns the open scene with its file and history, for reading.
   const Document& document() const;

   /// \brief builds one frame of the user interface.
   void frame();

   /// \brief asks to quit; asks about unsaved changes first.
   void requestQuit();

   /// \brief returns true once the editor is ready to close.
   bool shouldQuit() const;

   /// \brief returns true while work runs that needs frames without user input, such as an export.
   bool isBusy() const;

   /// \brief queues a command as if it came from the menu.
   void post(Command command);

   /// \brief selects one object, or nothing with -1.
   void select(int id);

   /// \brief turns the Properties panel to a page.
   void showPropertiesPage(PropertiesPage page);

   /// \brief opens a scene file and frames it; problems go to the log.
   void openScene(const std::filesystem::path& path);

   /// \brief looks at the scenes opened from now on through the camera stored in them.
   void useStoredCamera();

   /// \brief starts a viewport tool and plays mouse steps to it, for checks without a person at the screen.
   /// \param create_type_id the shape the drag-creation tool places, may be empty
   /// \brief opens the Retopology panel and generates the primary selection's mesh, as pressing Generate does.
   void generateRetopology();

   void playTool(const std::string& tool_id, const std::string& create_type_id, std::vector<ScriptedMouse> steps);

   /// \brief writes settings.json next to the program.
   void saveSettings();

   /// \brief writes a copy of the open scene into folder, under the scene's file name, without changing which file
   /// the scene belongs to; e.g. to keep it when the browser page loses its graphics.
   /// \return the file written, or nothing when it could not be written
   std::optional<std::filesystem::path> saveSceneCopy(const std::filesystem::path& folder);

private:
   enum class PendingAction
   {
      None,
      NewScene,
      FirstModel,
      OpenScene,
      OpenRecent,
      Quit,
   };

   void drawDockspace();

   /// \brief turns what follows the clock to this computer's time while the live clock is on.
   void showLiveClock();

   /// \brief brings every gear train back in mesh after an edit; does nothing while the scene stays as it is.
   void settleGears();
   void drawExtensionPanels();
   void drawCreator();
   void addSavedNode(NodeType node);
   void drawUnsavedCreatorPrompt();
   void saveAppearanceIfChanged();
   void handleToolShortcuts();
   /// \brief brings the first panel of the bottom strip, the Timeline, to the front.
   void focusTimeline();
   void buildDefaultLayout(unsigned int dockspace_id);
   void drawUnsavedChangesPrompt();
   void handleShortcuts();
   void run(Command command);
   void showSurrounding(Surrounding surrounding);
   void runOrAskToSave(PendingAction action);
   void runPending();
   void startHowTo(const std::string& id);
   void newScene();
   /// \brief tells the user in the log why no file dialog can open (Linux without zenity or kdialog); false then.
   bool fileDialogsWork();
   void openScene();
   bool saveScene(bool choose_path);
   void updateTitle();

   /// \brief reloads the open scene when its file changed on disk, so edits made outside the editor show up.
   void reloadSceneIfChanged();

   Settings _settings;
   Appearance _saved_appearance;  //!< as last written to the settings file
   NodeLibrary _library;
   Document _document;
   double _clock_shown_at = 0.0;  //!< when the live clock last moved the scene, seconds of ImGui::GetTime()
   int _settled_revision = -1;    //!< the document revision whose gear trains are known to be in mesh
   CommandQueue _commands;
   LogWindow _log;
   EditorExtensions _extensions;
   SceneBounds _scene_bounds;
   EditorContext _context;

   MainMenu _menu;
   Toolbar _toolbar;
   StatusBar _status_bar;
   PartPictures _pictures;
   UserParts _user_parts;
   UserPartDialog _user_part_dialog;
   CreatePanel _create_panel;
   LibraryPanel _library_panel;
   MaterialsPanel _materials_panel;
   CreatorPanel _creator;
   bool _ask_about_creator = false;  //!< quitting would drop what the Creator has not saved
   OutlinerPanel _outliner;
   ModifyPanel _modify_panel{_materials_panel};
   ViewportPanel _viewport;
   ShadertoyDialog _shadertoy_dialog;
   StlExportDialog _stl_dialog;
   RetopologyPanel _retopology;
   PrintDialog _print_dialog;
   ShortcutsWindow _shortcuts;
   AboutWindow _about;
   HowToPage _how_to_page;
   HowToGuide _how_to_guide;
   Finder _finder;
   VolumeSampler _sampler;

   GLFWwindow* _window = nullptr;
   std::string _title;
   bool _maximized = false;
   std::vector<const char*> _focus_panels;
   bool _reset_layout = false;
   float _layout_scale = 0.0f;  //!< the interface scale the panel sizes were made for; 0 until the layout is known
   bool _quit = false;
   bool _ask_to_save = false;
   PendingAction _pending = PendingAction::None;
   std::filesystem::path _pending_path;
   std::filesystem::file_time_type _scene_time{};  //!< write time of the scene file when it was last read or written
   int _watch_frames = 0;                          //!< counts frames, so the file is not asked about every frame
};

#endif  // EDITOR_H
