#include <GLFW/glfw3.h>
#include <imgui.h>
#include "gpu/frametimings.h"
#include "gpu/glversion.h"

// ImGuizmo.h needs ImGui's types declared first.
#include <ImGuizmo.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

#include "editor/editor.h"
#include "editor/settings.h"
#include "editor/snapshot.h"
#include "editor/theme.h"
#include "gpu/measuringprocesses.h"

namespace
{
const char* const layout_file = "layout.ini";
// Without input the loop sleeps up to this long, so an idle editor costs next to nothing.
constexpr double idle_wait_seconds = 0.1;
// helper processes that measure object boxes when ISOFORM_MEASURE_PROCESSES is set: a big object's long build does not
// hold up the small ones
constexpr int measuring_processes = 2;

float displayScale(GLFWwindow* window)
{
   float x = 1.0f;
   float y = 1.0f;
   glfwGetWindowContentScale(window, &x, &y);
   return std::max(1.0f, x);
}
}  // namespace

int main(int argc, char** argv)
{
   if (MeasuringProcesses::isHelper())
   {
      return MeasuringProcesses::runHelper();
   }
   // off by default: with the scene drawn from data the helpers make adding an object slower, not faster (issue #137);
   // started first when asked for, so they have their contexts by the time the first object is measured
   if (std::getenv("ISOFORM_MEASURE_PROCESSES") != nullptr)
   {
      MeasuringProcesses::shared().start(measuring_processes);
   }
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
   Snapshot snapshot;
   Settings& settings = editor.settings();
   glfwWindowHint(GLFW_MAXIMIZED, (settings.window_maximized && !snapshot.isActive()) ? GLFW_TRUE : GLFW_FALSE);
   GLFWwindow* window = glfwCreateWindow(settings.window_width, settings.window_height, "isoform", nullptr, nullptr);
   if (window == nullptr)
   {
      glfwTerminate();
      return 1;
   }
   glfwMakeContextCurrent(window);
   glfwSwapInterval(1);

   IMGUI_CHECKVERSION();
   ImGui::CreateContext();
   ImGuiIO& io = ImGui::GetIO();
   io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
   // Dragging inside a panel (the viewport above all) must never tear the panel out of the dock.
   io.ConfigWindowsMoveFromTitleBarOnly = true;
   const std::string layout_path = (programFolder() / layout_file).string();
   io.IniFilename = snapshot.isActive() ? nullptr : layout_path.c_str();
   theme::apply(displayScale(window));
   ImGui_ImplGlfw_InitForOpenGL(window, true);
   ImGui_ImplOpenGL3_Init(glversion::imguiGlslVersion());

   editor.initialize(window);
   snapshot.startTiming();
   if (argc > 1)
   {
      editor.openScene(std::filesystem::path(argv[1]));
   }
   else if (!snapshot.scene().empty())
   {
      editor.openScene(snapshot.scene());
   }
   editor.select(snapshot.selection());
   for (const Command command : snapshot.commands())
   {
      editor.post(command);
   }
   if (!snapshot.tool().empty())
   {
      editor.playTool(snapshot.tool(), snapshot.toolNode(), snapshot.mouseSteps());
   }

   while (!editor.shouldQuit())
   {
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
      glClearColor(theme::app_background.x, theme::app_background.y, theme::app_background.z, 1.0f);
      glClear(GL_COLOR_BUFFER_BIT);
      ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
      snapshot.waitForGpu(FrameStage::UiWait);
      if (snapshot.frameDone(width, height, editor.isBusy()))
      {
         break;
      }
      {
         FrameTimer timer(FrameStage::Swap);
         glfwSwapBuffers(window);
      }
      snapshot.waitForGpu(FrameStage::PresentWait);
   }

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
   glfwDestroyWindow(window);
   glfwTerminate();
   return 0;
}
