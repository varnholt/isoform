#include "editor/snapshot.h"

#include "editor/editorcontext.h"

#include <GLFW/glfw3.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

namespace
{
// Enough frames for fonts, the dock layout, the first shader compile and a full-resolution frame.
constexpr int frames_before_capture = 30;
// a scene that never settles is captured anyway after this long, so a scripted run always ends
constexpr float settle_timeout_seconds = 300.0f;
constexpr int alt_held = 8;  // ISOFORM_SNAPSHOT_INPUT buttons bit that holds the Alt key
constexpr int bmp_header_size = 54;
constexpr int bmp_info_size = 40;
constexpr int bytes_per_pixel = 3;
constexpr int bmp_row_alignment = 4;

void writeLittleEndian(std::ofstream& file, std::uint32_t value, int bytes)
{
   for (int i = 0; i < bytes; ++i)
   {
      file.put(static_cast<char>((value >> (8 * i)) & 0xFFu));
   }
}

void writeBmp(const std::filesystem::path& path, int width, int height, const std::vector<unsigned char>& rgb)
{
   const int row_size = ((width * bytes_per_pixel + bmp_row_alignment - 1) / bmp_row_alignment) * bmp_row_alignment;
   std::ofstream file(path, std::ios::binary);
   file.put('B');
   file.put('M');
   writeLittleEndian(file, static_cast<std::uint32_t>(bmp_header_size + row_size * height), 4);
   writeLittleEndian(file, 0, 4);
   writeLittleEndian(file, bmp_header_size, 4);
   writeLittleEndian(file, bmp_info_size, 4);
   writeLittleEndian(file, static_cast<std::uint32_t>(width), 4);
   writeLittleEndian(file, static_cast<std::uint32_t>(height), 4);
   writeLittleEndian(file, 1, 2);
   writeLittleEndian(file, bytes_per_pixel * 8, 2);
   for (int i = 0; i < 6; ++i)
   {
      writeLittleEndian(file, 0, 4);
   }
   // GL rows start at the bottom, like BMP rows; BMP wants blue, green, red.
   std::vector<char> row(static_cast<std::size_t>(row_size), 0);
   for (int y = 0; y < height; ++y)
   {
      for (int x = 0; x < width; ++x)
      {
         const std::size_t source = (static_cast<std::size_t>(y) * width + x) * bytes_per_pixel;
         row[static_cast<std::size_t>(x) * bytes_per_pixel + 0] = static_cast<char>(rgb[source + 2]);
         row[static_cast<std::size_t>(x) * bytes_per_pixel + 1] = static_cast<char>(rgb[source + 1]);
         row[static_cast<std::size_t>(x) * bytes_per_pixel + 2] = static_cast<char>(rgb[source + 0]);
      }
      file.write(row.data(), row_size);
   }
}
}  // namespace

Snapshot::Snapshot()
{
   if (const char* path = std::getenv("ISOFORM_SNAPSHOT"))
   {
      _path = path;
   }
   if (const char* times = std::getenv("ISOFORM_SNAPSHOT_FRAME_TIMES"))
   {
      _frame_times_path = times;
      if (isActive() && !_frame_times_path.empty())
      {
         frame_timings.emplace();
         const auto* sync = std::getenv("ISOFORM_SNAPSHOT_SYNC");
         _synchronize = sync && std::string(sync) == "1";
      }
   }
   if (const char* scene = std::getenv("ISOFORM_SNAPSHOT_SCENE"))
   {
      _scene = scene;
   }
   _frames_before_capture = frames_before_capture;
   if (const char* frames = std::getenv("ISOFORM_SNAPSHOT_FRAMES"))
   {
      _frames_before_capture = std::max(std::atoi(frames), 1);
   }
   if (const char* id = std::getenv("ISOFORM_SNAPSHOT_SELECT"))
   {
      _selection = std::atoi(id);
   }
   if (const char* tool = std::getenv("ISOFORM_SNAPSHOT_TOOL"))
   {
      const std::string text = tool;
      const std::size_t colon = text.find(':');
      _tool = text.substr(0, colon);
      _tool_node = (colon == std::string::npos) ? std::string() : text.substr(colon + 1);
   }
   if (const char* events = std::getenv("ISOFORM_SNAPSHOT_INPUT"))
   {
      std::stringstream stream(events);
      for (std::string step; std::getline(stream, step, ';');)
      {
         Input event{};
         if (std::sscanf(step.c_str(), "%d,%f,%f,%d", &event.frame, &event.x, &event.y, &event.buttons) == 4)
         {
            _input.push_back(event);
         }
      }
   }
   if (const char* steps = std::getenv("ISOFORM_SNAPSHOT_MOUSE"))
   {
      std::stringstream stream(steps);
      for (std::string step; std::getline(stream, step, ';');)
      {
         ScriptedMouse mouse;
         int down = 0;
         if (std::sscanf(step.c_str(), "%f,%f,%d", &mouse.position.x, &mouse.position.y, &down) == 3)
         {
            mouse.down = (down != 0);
            _mouse_steps.push_back(mouse);
         }
      }
   }
   if (const char* panel = std::getenv("ISOFORM_SNAPSHOT_PANEL"))
   {
      const std::map<std::string, const char*> panels{
         {"create", panel_names::create},
         {"materials", panel_names::materials},
         {"scene", panel_names::scene},
         {"modify", panel_names::modify},
      };
      const std::string text = panel;
      const std::size_t colon = text.find(':');
      const auto it = panels.find(text.substr(0, colon));
      if (it != panels.end())
      {
         _panel = it->second;
         _panel_scroll = (colon == std::string::npos) ? 0.0f : std::clamp(std::strtof(text.c_str() + colon + 1, nullptr), 0.0f, 1.0f);
      }
   }
   const char* names = std::getenv("ISOFORM_SNAPSHOT_COMMANDS");
   if (names == nullptr)
   {
      return;
   }
   const std::map<std::string, Command> known{
      {"stl", Command::ExportStl},
      {"plates", Command::PrintLayout},
      {"shadertoy", Command::ExportShadertoy},
      {"shortcuts", Command::ShowShortcuts},
      {"top", Command::ViewTop},
      {"front", Command::ViewFront},
      {"left", Command::ViewLeft},
      {"perspective", Command::ViewPerspective},
      {"zoom", Command::ZoomExtents},
      {"zoom_selected", Command::ZoomSelected},
      {"rotate", Command::ToolRotate},
      {"scale", Command::ToolScale},
      {"maximize", Command::MaximizeViewport},
      {"draft", Command::ToggleDraftShading},
      {"matcap", Command::ToggleMatcap},
      {"print_checks", Command::TogglePrintChecks},
   };
   std::stringstream stream(names);
   for (std::string name; std::getline(stream, name, ',');)
   {
      const auto it = known.find(name);
      if (it != known.end())
      {
         _commands.push_back(it->second);
      }
   }
}

bool Snapshot::isActive() const
{
   return !_path.empty();
}

const std::vector<Command>& Snapshot::commands() const
{
   return _commands;
}

const std::string& Snapshot::tool() const
{
   return _tool;
}

const std::string& Snapshot::toolNode() const
{
   return _tool_node;
}

const std::vector<ScriptedMouse>& Snapshot::mouseSteps() const
{
   return _mouse_steps;
}

const std::filesystem::path& Snapshot::scene() const
{
   return _scene;
}

int Snapshot::selection() const
{
   return _selection;
}

void Snapshot::showPanel() const
{
   if (_panel.empty())
   {
      return;
   }
   // The panel exists from the second frame on; its scroll range is known once it has been laid out.
   ImGuiWindow* window = ImGui::FindWindowByName(_panel.c_str());
   if (window == nullptr)
   {
      return;
   }
   ImGui::SetWindowFocus(_panel.c_str());
   ImGui::SetScrollY(window, _panel_scroll * window->ScrollMax.y);
}

void Snapshot::replayInput() const
{
   if (!isActive())
   {
      return;
   }
   auto& io = ImGui::GetIO();
   io.ConfigInputTrickleEventQueue = false;
   for (auto it = _input.rbegin(); it != _input.rend(); ++it)
   {
      if (_frames < it->frame)
      {
         continue;
      }
      io.AddMousePosEvent(it->x, it->y);
      for (int button = 0; button < 3; ++button)
      {
         io.AddMouseButtonEvent(button, (it->buttons & (1 << button)) != 0);
      }
      io.AddKeyEvent(ImGuiMod_Alt, (it->buttons & alt_held) != 0);
      return;
   }
   // without scripted input the real pointer stays out, so wherever it rests it cannot hover a control into the picture
   io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
}

void Snapshot::waitForGpu(FrameStage stage) const
{
   if (_synchronize)
   {
      FrameTimer timer(stage);
      glFinish();
   }
}

void Snapshot::startTiming()
{
   _frame_start = std::chrono::steady_clock::now();
   _started = _frame_start;
}

bool Snapshot::frameDone(int framebuffer_width, int framebuffer_height, bool editor_busy)
{
   if (!isActive())
   {
      return false;
   }
   const auto now = std::chrono::steady_clock::now();
   _frame_times_ms.push_back(std::chrono::duration<float, std::milli>(now - _frame_start).count());
   _frame_start = now;
   if (!_frame_times_path.empty())
   {
      _stages.push_back(*frame_timings);
      frame_timings.emplace();
   }
   if (++_frames < _frames_before_capture)
   {
      return false;
   }
   if (editor_busy)
   {
      if (std::chrono::duration<float>(now - _started).count() < settle_timeout_seconds)
      {
         return false;
      }
      std::fprintf(stderr, "snapshot: the editor did not settle within %.0f s; capturing anyway\n", settle_timeout_seconds);
   }
   if (!_frame_times_path.empty())
   {
      std::ofstream stages(std::filesystem::path(_frame_times_path) += ".stages.csv");
      stages << "frame,total_ms,start_ms,ready_ms,finish_ms,draw_ms,bounds_ms,swap_ms,pick_ms,"
                "link_status_ms,editor_wait_ms,ui_wait_ms,present_wait_ms\n";
      for (std::size_t i = 0; i < _stages.size(); ++i)
      {
         stages << i + 1 << ',' << _frame_times_ms[i];
         for (const double elapsed : _stages[i])
         {
            stages << ',' << elapsed;
         }
         stages << '\n';
      }
      std::ofstream file(_frame_times_path);
      for (const float time : _frame_times_ms)
      {
         file << time << '\n';
      }
   }
   std::vector<unsigned char> rgb(static_cast<std::size_t>(framebuffer_width) * framebuffer_height * bytes_per_pixel);
   glPixelStorei(GL_PACK_ALIGNMENT, 1);
   glReadPixels(0, 0, framebuffer_width, framebuffer_height, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
   writeBmp(_path, framebuffer_width, framebuffer_height, rgb);
   return true;
}
