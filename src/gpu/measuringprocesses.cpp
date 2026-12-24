#include "gpu/measuringprocesses.h"
#include "gpu/glversion.h"

#include "gpu/gl.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <utility>

#include "core/shadergenerator.h"
#include "gpu/boundsmeasurement.h"
#include "gpu/cellsampler.h"
#include "gpu/cellsamplercache.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{
// set in the environment of a helper, so the program runs the helper's loop instead of the editor
constexpr const char* helper_variable = "ISOFORM_MEASURING_PROCESS";
constexpr std::uint32_t greeting_ready = 1;
constexpr std::uint32_t reply_box = 0;
constexpr std::uint32_t reply_no_box = 1;
constexpr std::uint32_t reply_failed = 2;

#ifdef _WIN32
bool readExactly(HANDLE pipe, void* data, std::size_t size)
{
   auto* bytes = static_cast<char*>(data);
   while (size > 0)
   {
      DWORD read = 0;
      if (!ReadFile(pipe, bytes, static_cast<DWORD>(size), &read, nullptr) || (read == 0))
      {
         return false;
      }
      bytes += read;
      size -= read;
   }
   return true;
}

bool writeExactly(HANDLE pipe, const void* data, std::size_t size)
{
   const auto* bytes = static_cast<const char*>(data);
   while (size > 0)
   {
      DWORD written = 0;
      if (!WriteFile(pipe, bytes, static_cast<DWORD>(size), &written, nullptr) || (written == 0))
      {
         return false;
      }
      bytes += written;
      size -= written;
   }
   return true;
}

bool readNumber(HANDLE pipe, std::uint32_t& value)
{
   return readExactly(pipe, &value, sizeof(value));
}

bool writeNumber(HANDLE pipe, std::uint32_t value)
{
   return writeExactly(pipe, &value, sizeof(value));
}

// a count followed by that many elements
template <typename Elements>
bool readElements(HANDLE pipe, Elements& elements)
{
   std::uint32_t count = 0;
   if (!readNumber(pipe, count))
   {
      return false;
   }
   elements.resize(count);
   return (count == 0) || readExactly(pipe, elements.data(), count * sizeof(elements[0]));
}

template <typename Elements>
bool writeElements(HANDLE pipe, const Elements& elements)
{
   return writeNumber(pipe, static_cast<std::uint32_t>(elements.size())) &&
          (elements.empty() || writeExactly(pipe, elements.data(), elements.size() * sizeof(elements[0])));
}

bool writeBox(HANDLE pipe, const Bounds& box)
{
   const float corners[] = {box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z};
   return writeExactly(pipe, corners, sizeof(corners));
}

bool readBox(HANDLE pipe, Bounds& box)
{
   float corners[6] = {};
   if (!readExactly(pipe, corners, sizeof(corners)))
   {
      return false;
   }
   box.min = {corners[0], corners[1], corners[2]};
   box.max = {corners[3], corners[4], corners[5]};
   return true;
}
#endif
}  // namespace

struct MeasuringProcesses::Helper
{
#ifdef _WIN32
   HANDLE process = nullptr;
   HANDLE input = nullptr;   //!< the helper's standard input, written here
   HANDLE output = nullptr;  //!< the helper's standard output, read here
#endif
   bool greeted = false;  //!< the helper said its context works
};

MeasuringProcesses& MeasuringProcesses::shared()
{
   static MeasuringProcesses processes;
   return processes;
}

bool MeasuringProcesses::isHelper()
{
   const char* value = std::getenv(helper_variable);
   return (value != nullptr) && (std::string_view(value) == "1");
}

int MeasuringProcesses::runHelper()
{
#ifdef _WIN32
   const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
   const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
   GLFWwindow* window = nullptr;
   if (glfwInit())
   {
      glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, glversion::major());
      glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, glversion::minor());
      glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
      glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
      glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
      window = glfwCreateWindow(1, 1, "Measuring", nullptr, nullptr);
   }
   if (window != nullptr)
   {
      glfwMakeContextCurrent(window);
   }
   std::string error;
   const bool ready = (window != nullptr) && loadGlFunctions(error);
   if (!writeNumber(output, ready ? greeting_ready : 0) || !ready)
   {
      glfwTerminate();
      return 1;
   }

   {
      // the GL objects go before the context
      CellSamplerCache programs;
      CellBuffers buffers;
      GeneratedScene scene;
      while (readElements(input, scene.code) && readElements(input, scene.parameters))
      {
         BoundsMeasurement measurement(std::move(scene), std::move(buffers));
         while (!measurement.step(programs, true))
         {
         }
         buffers = measurement.takeBuffers();
         scene = GeneratedScene();
         const auto& box = measurement.result();
         const bool sent = !measurement.error().empty()
                              ? (writeNumber(output, reply_failed) && writeBox(output, {}) && writeElements(output, measurement.error()))
                           : box ? (writeNumber(output, reply_box) && writeBox(output, *box) && writeNumber(output, 0))
                                 : (writeNumber(output, reply_no_box) && writeBox(output, {}) && writeNumber(output, 0));
         if (!sent)
         {
            break;
         }
      }
   }
   glfwTerminate();
   return 0;
#else
   return 1;
#endif
}

MeasuringProcesses::~MeasuringProcesses()
{
#ifdef _WIN32
   // helpers keep nothing worth saving: ending them also ends any measurement still waiting for one
   std::unique_lock lock(_mutex);
   for (const auto& helper : _helpers)
   {
      TerminateProcess(helper->process, 0);
   }
   _changed.wait(lock, [this] { return _in_flight == 0; });
   for (const auto& helper : _helpers)
   {
      CloseHandle(helper->input);
      CloseHandle(helper->output);
      CloseHandle(helper->process);
   }
#endif
}

void MeasuringProcesses::start(int count)
{
#ifdef _WIN32
   std::wstring program(MAX_PATH, L'\0');
   const DWORD length = GetModuleFileNameW(nullptr, program.data(), static_cast<DWORD>(program.size()));
   if ((length == 0) || (length >= program.size()))
   {
      return;
   }
   program.resize(length);
   std::wstring command = L"\"" + program + L"\"";
   const std::wstring variable(helper_variable, helper_variable + std::string_view(helper_variable).size());

   std::lock_guard lock(_mutex);
   SetEnvironmentVariableW(variable.c_str(), L"1");
   for (int i = 0; i < count; ++i)
   {
      SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
      HANDLE child_input = nullptr;
      HANDLE input = nullptr;
      HANDLE output = nullptr;
      HANDLE child_output = nullptr;
      if (!CreatePipe(&child_input, &input, &inherited, 0))
      {
         break;
      }
      if (!CreatePipe(&output, &child_output, &inherited, 0))
      {
         CloseHandle(child_input);
         CloseHandle(input);
         break;
      }
      // only the helper's own ends are inherited
      SetHandleInformation(input, HANDLE_FLAG_INHERIT, 0);
      SetHandleInformation(output, HANDLE_FLAG_INHERIT, 0);

      STARTUPINFOW startup{};
      startup.cb = sizeof(startup);
      startup.dwFlags = STARTF_USESTDHANDLES;
      startup.hStdInput = child_input;
      startup.hStdOutput = child_output;
      startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
      PROCESS_INFORMATION started{};
      // below normal priority: a long build must not take the processor from the editor's frames
      const bool created = CreateProcessW(
         program.c_str(),
         command.data(),
         nullptr,
         nullptr,
         TRUE,
         CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS,
         nullptr,
         nullptr,
         &startup,
         &started
      );
      CloseHandle(child_input);
      CloseHandle(child_output);
      if (!created)
      {
         CloseHandle(input);
         CloseHandle(output);
         break;
      }
      CloseHandle(started.hThread);
      auto helper = std::make_unique<Helper>();
      helper->process = started.hProcess;
      helper->input = input;
      helper->output = output;
      _idle.push_back(helper.get());
      _helpers.push_back(std::move(helper));
      ++_working;
   }
   SetEnvironmentVariableW(variable.c_str(), nullptr);
#else
   (void)count;
#endif
}

bool MeasuringProcesses::isAvailable() const
{
   std::lock_guard lock(_mutex);
   return _working > 0;
}

MeasuringProcesses::Measured MeasuringProcesses::measure(const std::string& code, const std::vector<float>& parameters, StopToken stop)
{
   Measured measured;
   Helper* helper = nullptr;
   {
      std::unique_lock lock(_mutex);
      // nothing wakes this wait when the caller stops, so it looks at the stop flag every few milliseconds
      while (_idle.empty() && (_working > 0))
      {
         if (stop.stopRequested())
         {
            measured.outcome = Outcome::Cancelled;
            return measured;
         }
         _changed.wait_for(lock, std::chrono::milliseconds(10));
      }
      if (_idle.empty())
      {
         return measured;
      }
      helper = _idle.back();
      _idle.pop_back();
      ++_in_flight;
   }

#ifdef _WIN32
   bool works = true;
   if (!helper->greeted)
   {
      std::uint32_t greeting = 0;
      works = readNumber(helper->output, greeting) && (greeting == greeting_ready);
      helper->greeted = works;
   }
   std::uint32_t reply = reply_failed;
   works = works && writeElements(helper->input, code) && writeElements(helper->input, parameters) && readNumber(helper->output, reply) &&
           readBox(helper->output, measured.box) && readElements(helper->output, measured.error);
   release(helper, works);
   if (works)
   {
      measured.outcome = (reply == reply_box) ? Outcome::Box : (reply == reply_no_box) ? Outcome::NoBox : Outcome::Failed;
   }
#else
   (void)code;
   (void)parameters;
   release(helper, false);
#endif
   return measured;
}

void MeasuringProcesses::release(Helper* helper, bool works)
{
   {
      std::lock_guard lock(_mutex);
      if (works)
      {
         _idle.push_back(helper);
      }
      else
      {
         --_working;
      }
      --_in_flight;
   }
   _changed.notify_all();
}
