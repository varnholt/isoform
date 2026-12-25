#include "editor/weblink.h"

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// shellapi.h needs the types of windows.h
#include <shellapi.h>
#else
#include <cstdlib>
#endif

#if defined(__EMSCRIPTEN__)
// clang-format off
EM_JS(void, openInNewTab, (const char* url), {
   window.open(UTF8ToString(url), "_blank", "noopener");
});
// clang-format on
#endif

void weblink::open(const std::string& url)
{
#if defined(__EMSCRIPTEN__)
   openInNewTab(url.c_str());
#elif defined(_WIN32)
   ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
#if defined(__APPLE__)
   const std::string command = "open '" + url + "'";
#else
   const std::string command = "xdg-open '" + url + "' >/dev/null 2>&1 &";
#endif
   // Nothing to do when it fails: there is no browser to show the page in.
   [[maybe_unused]] const int status = std::system(command.c_str());
#endif
}
