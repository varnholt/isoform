#ifndef WEBLINK_H
#define WEBLINK_H

#include <string>

/// \brief opens web pages in the system's browser, or in a new tab when the editor itself runs in a browser.
namespace weblink
{
/// \brief opens the page. The address must be a fixed https link of the program, never text from a file or a user.
void open(const std::string& url);
}  // namespace weblink

#endif  // WEBLINK_H
