#include <GLFW/glfw3.h>
#include <imgui.h>
#include "gpu/frametimings.h"
#include "gpu/glversion.h"

// ImGuizmo.h needs ImGui's types declared first.
#include <ImGuizmo.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>

#include "editor/browserfiles.h"
#include "editor/editor.h"
#include "editor/settings.h"
#include "editor/snapshot.h"
#include "editor/startuptimes.h"
#include "editor/theme.h"

#ifdef __EMSCRIPTEN__
#include <GLFW/emscripten_glfw3.h>
#include <emscripten/emscripten.h>
#endif

#ifdef _WIN32
// from user32, which GLFW links; declared here because windows.h clashes with the GL headers above
extern "C" __declspec(dllimport) void __stdcall DisableProcessWindowsGhosting();
#endif

namespace
{
const char* const layout_file = "layout.ini";
// Without input the loop sleeps up to this long, so an idle editor costs next to nothing.
constexpr double idle_wait_seconds = 0.1;

float displayScale(GLFWwindow* window)
{
   float x = 1.0f;
   float y = 1.0f;
   glfwGetWindowContentScale(window, &x, &y);
   return std::max(1.0f, x);
}

struct FrameLoop
{
   Editor& editor;
   Snapshot& snapshot;
   GLFWwindow* window;
};

#ifndef __EMSCRIPTEN__
// Shows a word in the window before the editor builds its first programs. On a first start the graphics driver compiles
// every shader from its source, and the window would otherwise stay blank (or white) for seconds.
void showStartingFrame(GLFWwindow* window)
{
   ImGui_ImplOpenGL3_NewFrame();
   ImGui_ImplGlfw_NewFrame();
   ImGui::NewFrame();
   const ImGuiViewport* viewport = ImGui::GetMainViewport();
   constexpr auto text = "Starting Isoform...";
   const ImVec2 size = ImGui::CalcTextSize(text);
   ImGui::GetForegroundDrawList()->AddText(
      {viewport->Pos.x + (viewport->Size.x - size.x) * 0.5f, viewport->Pos.y + (viewport->Size.y - size.y) * 0.5f},
      ImGui::GetColorU32(theme::colors().text_dim),
      text
   );
   ImGui::Render();
   int width = 0;
   int height = 0;
   glfwGetFramebufferSize(window, &width, &height);
   glViewport(0, 0, width, height);
   glClearColor(theme::colors().app_background.x, theme::colors().app_background.y, theme::colors().app_background.z, 1.0f);
   glClear(GL_COLOR_BUFFER_BIT);
   ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
   glfwSwapBuffers(window);
}
#endif

// one frame of the editor: input, panels, drawing; false when the snapshot harness is done
bool runFrame(FrameLoop& loop)
{
   Editor& editor = loop.editor;
   Snapshot& snapshot = loop.snapshot;
   GLFWwindow* window = loop.window;
   if (editor.isBusy() || snapshot.isActive())
   {
      glfwPollEvents();
   }
   else
   {
      glfwWaitEventsTimeout(idle_wait_seconds);
   }
   if (glfwWindowShouldClose(window))
   {
      glfwSetWindowShouldClose(window, GLFW_FALSE);
      editor.requestQuit();
   }
   // a changed appearance takes effect between frames; new fonts need a new texture, which NewFrame makes
   if (theme::update(editor.settings().appearance, displayScale(window)))
   {
      ImGui_ImplOpenGL3_DestroyFontsTexture();
   }
   ImGui_ImplOpenGL3_NewFrame();
   ImGui_ImplGlfw_NewFrame();
   snapshot.replayInput();
   ImGui::NewFrame();
   ImGuizmo::BeginFrame();
   snapshot.showPanel();
   editor.frame();
   snapshot.waitForGpu(FrameStage::EditorWait);
   ImGui::Render();

   int width = 0;
   int height = 0;
   glfwGetFramebufferSize(window, &width, &height);
   glViewport(0, 0, width, height);
   glClearColor(theme::colors().app_background.x, theme::colors().app_background.y, theme::colors().app_background.z, 1.0f);
   glClear(GL_COLOR_BUFFER_BIT);
   ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
   snapshot.waitForGpu(FrameStage::UiWait);
   if (snapshot.frameDone(width, height, editor.isBusy()))
   {
      return false;
   }
   {
      FrameTimer timer(FrameStage::Swap);
      glfwSwapBuffers(window);
   }
   startuptimes::mark("first_frame");
   snapshot.waitForGpu(FrameStage::PresentWait);
   return true;
}
}  // namespace

int main(int argc, char** argv)
{
#ifdef _WIN32
   // Windows covers a window that takes no messages for five seconds with a faded copy titled "Not Responding". NVIDIA
   // can take that long to hand over a new viewport program, and the editor's last frame already says it is waiting
   // for the driver (see LatestShaderBuild::isHandingOver), so keep that frame on screen.
   DisableProcessWindowsGhosting();
#endif
   if (!glfwInit())
   {
      return 1;
   }
   glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, glversion::major());
   glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, glversion::minor());
   glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
   glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);  // macOS gives a core context only with this

   // The editor owns GPU objects, so it is created before the window (for its size) and destroyed before the context.
   auto editor_owner = std::make_unique<Editor>();
   Editor& editor = *editor_owner;
#ifdef __EMSCRIPTEN__
   // lives as long as the page, like the frame loop below
   static Snapshot snapshot;
#else
   Snapshot snapshot;
#endif
   Settings& settings = editor.settings();
   glfwWindowHint(GLFW_MAXIMIZED, (settings.window_maximized && !snapshot.isActive()) ? GLFW_TRUE : GLFW_FALSE);
   // a scripted run must not cover what the person at the screen is doing
   glfwWindowHint(GLFW_VISIBLE, snapshot.isActive() ? GLFW_FALSE : GLFW_TRUE);
   GLFWwindow* window = glfwCreateWindow(settings.window_width, settings.window_height, "Isoform", nullptr, nullptr);
   if (window == nullptr)
   {
      glfwTerminate();
      return 1;
   }
#ifdef __EMSCRIPTEN__
   // the canvas fills the browser window and follows its size
   emscripten_glfw_make_canvas_resizable(window, "window", nullptr);
#endif
   startuptimes::mark("window");
   glfwMakeContextCurrent(window);
#ifndef __EMSCRIPTEN__
   // the browser paces the frames itself
   glfwSwapInterval(1);
#endif

   IMGUI_CHECKVERSION();
   ImGui::CreateContext();
   ImGuiIO& io = ImGui::GetIO();
   io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
   // Dragging inside a panel (the viewport above all) must never tear the panel out of the dock.
   io.ConfigWindowsMoveFromTitleBarOnly = true;
   static const std::string layout_path = (settingsFolder() / layout_file).string();
   io.IniFilename = snapshot.isActive() ? nullptr : layout_path.c_str();
   theme::update(settings.appearance, displayScale(window));
   ImGui_ImplGlfw_InitForOpenGL(window, true);
   ImGui_ImplOpenGL3_Init(glversion::imguiGlslVersion());
#ifndef __EMSCRIPTEN__
   showStartingFrame(window);
   startuptimes::mark("starting_frame");
#endif

   editor.initialize(window);
   startuptimes::mark("initialized");
   snapshot.startTiming();
   if (snapshot.usesStoredCamera())
   {
      editor.useStoredCamera();
   }
   if (argc > 1)
   {
      editor.openScene(std::filesystem::path(argv[1]));
   }
   else if (!snapshot.scene().empty())
   {
      editor.openScene(snapshot.scene());
   }
   editor.select(snapshot.selection());
   editor.showPropertiesPage(snapshot.propertiesPage());
   for (const Command command : snapshot.commands())
   {
      editor.post(command);
   }
   if (snapshot.generatesRetopology())
   {
      editor.generateRetopology();
   }
   if (!snapshot.tool().empty())
   {
      editor.playTool(snapshot.tool(), snapshot.toolNode(), snapshot.mouseSteps());
   }

#ifdef __EMSCRIPTEN__
   // The browser drives the frames from its animation callback, and the page never tears the editor down: the call
   // below does not return, so nothing on this stack may be needed later.
   static FrameLoop loop{*editor_owner.release(), snapshot, window};
   std::filesystem::create_directories(browserfiles::downloadFolder());
   browserfiles::setSceneKeeper([](const std::filesystem::path& folder) { return loop.editor.saveSceneCopy(folder); });
   emscripten_set_main_loop_arg(
      [](void* state)
      {
         auto& frame_loop = *static_cast<FrameLoop*>(state);
         runFrame(frame_loop);
         browserfiles::offerSavedFiles();
         if (const auto picked = browserfiles::takePickedFile(browserfiles::scene_requester))
         {
            frame_loop.editor.openScene(*picked);
         }
         const Document& document = frame_loop.editor.document();
         browserfiles::keepSceneWhenSettled({document.generation(), document.revision()});
      },
      &loop,
      0,
      true
   );
#else
   FrameLoop loop{editor, snapshot, window};
   while (!editor.shouldQuit() && runFrame(loop))
   {
   }
#endif

   if (!snapshot.isActive())
   {
      settings.window_maximized = (glfwGetWindowAttrib(window, GLFW_MAXIMIZED) == GLFW_TRUE);
      if (!settings.window_maximized)
      {
         glfwGetWindowSize(window, &settings.window_width, &settings.window_height);
      }
      editor.saveSettings();
   }
   glfwHideWindow(window);
   editor_owner.reset();
   ImGui_ImplOpenGL3_Shutdown();
   ImGui_ImplGlfw_Shutdown();
   ImGui::DestroyContext();
#ifdef _WIN32
   // Everything is saved by now. Destroying the GL context waits until the driver finishes every compile still running,
   // and a large program left over from the first start can keep the closed editor alive for half a minute.
   std::fflush(nullptr);
   std::_Exit(0);
#endif
   glfwDestroyWindow(window);
   glfwTerminate();
   return 0;
}
