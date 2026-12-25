#ifndef MEASUREDBOXCACHE_H
#define MEASUREDBOXCACHE_H

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>

#include "core/bounds.h"
#include "core/shadergenerator.h"

/// \brief remembers measured object boxes in a file, so a scene opened again shows at once instead of first building a
/// measuring program for every object (#8).
///
/// A box is kept under a hash of the object's measuring code and values: the same code measures to the same box, so a
/// kept box is the one measuring would find. Boxes measured with another graphics driver or another Isoform version are
/// dropped when the file is read. Code that reads sculpt volumes is never kept, since the code does not say what the
/// volume holds.
class MeasuredBoxCache
{
public:
   /// \brief what measuring found for some code
   struct Entry
   {
      std::optional<Bounds> box;  //!< empty for an object without a box, e.g. a half space
   };

   /// \brief reads the boxes kept in this file and keeps new ones there; needs a current GL context.
   void open(const std::filesystem::path& file);

   /// \brief returns the key some measuring code is kept under, or nothing for code that cannot be kept.
   static std::optional<std::uint64_t> keyOf(const GeneratedScene& code);

   /// \brief returns what measuring found for this key, or nullptr when it was never measured.
   const Entry* find(std::uint64_t key) const;

   /// \brief keeps a measurement, also in the file.
   void store(std::uint64_t key, const Entry& entry);

private:
   void read(const std::string& stamp);
   void rewrite(const std::string& stamp) const;

   std::filesystem::path _file;  //!< empty until open()
   std::unordered_map<std::uint64_t, Entry> _entries;
};

#endif  // MEASUREDBOXCACHE_H
