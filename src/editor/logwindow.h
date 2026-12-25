#ifndef LOGWINDOW_H
#define LOGWINDOW_H

#include <string>
#include <vector>

/// \brief a window listing messages such as node files that failed to load.
class LogWindow
{
public:
   enum class Level
   {
      Info,
      Error,
   };

   /// \brief adds a message; an error also opens the window.
   void add(Level level, const std::string& message);

   /// \brief opens the window.
   void show();

   /// \brief draws the window when it is open.
   void draw();

private:
   struct Entry
   {
      Level level;
      std::string message;
   };

   std::vector<Entry> _entries;
   bool _open = false;
};

#endif  // LOGWINDOW_H
