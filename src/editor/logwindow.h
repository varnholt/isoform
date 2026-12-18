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

   /// \brief returns the number of errors so far.
   int errorCount() const;

private:
   struct Entry
   {
      Level level;
      std::string message;
   };

   std::vector<Entry> _entries;
   bool _open = false;
   int _error_count = 0;
};

#endif  // LOGWINDOW_H
