#include "gpu/measuredboxcache.h"

#include <array>
#include <bit>
#include <charconv>
#include <fstream>
#include <span>
#include <string_view>
#include <vector>

#include "gpu/gl.h"

namespace
{
// raise when measuring finds different boxes for the same code, so boxes kept by older builds are dropped
constexpr int measuring_revision = 1;
// a file with more boxes than this is cut down to the newest half when it is read
constexpr std::size_t max_kept_boxes = 20000;
constexpr std::string_view no_box = "-";

// 64-bit FNV-1a: stable across runs and builds, unlike std::hash, which a library may seed
constexpr std::uint64_t fnv_offset = 0xcbf29ce484222325ull;
constexpr std::uint64_t fnv_prime = 0x100000001b3ull;

void hashBytes(std::uint64_t& hash, std::span<const std::byte> bytes)
{
   for (const auto byte : bytes)
   {
      hash = (hash ^ static_cast<std::uint64_t>(byte)) * fnv_prime;
   }
}

// hashes the size first, so two pieces that meet at another place give another hash
void hashPiece(std::uint64_t& hash, std::span<const std::byte> bytes)
{
   const auto size = static_cast<std::uint64_t>(bytes.size());
   hashBytes(hash, std::as_bytes(std::span(&size, 1)));
   hashBytes(hash, bytes);
}

std::string glText(GLenum name)
{
   const auto* text = reinterpret_cast<const char*>(glGetString(name));
   return (text != nullptr) ? text : "";
}

// says what made the boxes: a box measured by another driver or another Isoform may differ in its last bits
std::string makeStamp()
{
   return "isoform measured boxes " + std::to_string(measuring_revision) + " | " + APP_VERSION + " | " + glText(GL_RENDERER) + " | " +
          glText(GL_VERSION);
}

// floats are written as their bits, so a box reads back exactly as it was measured
std::string formatEntry(std::uint64_t key, const MeasuredBoxCache::Entry& entry)
{
   std::array<char, 20> number{};
   auto hex = [&](std::uint64_t value)
   { return std::string(number.data(), std::to_chars(number.data(), number.data() + number.size(), value, 16).ptr); };

   std::string line = hex(key);
   if (!entry.box)
   {
      line += ' ';
      line += no_box;
      return line;
   }
   for (const auto& corner : {entry.box->min, entry.box->max})
   {
      for (int axis = 0; axis < 3; ++axis)
      {
         line += ' ' + hex(std::bit_cast<std::uint32_t>(corner[axis]));
      }
   }
   return line;
}

// reads a line written by formatEntry; false for anything else, e.g. a line cut off by a crash
bool parseEntry(std::string_view line, std::uint64_t& key, MeasuredBoxCache::Entry& entry)
{
   std::vector<std::string_view> fields;
   while (!line.empty())
   {
      const auto space = line.find(' ');
      fields.push_back(line.substr(0, space));
      line = (space == std::string_view::npos) ? std::string_view() : line.substr(space + 1);
   }
   auto parseHex = [](std::string_view field, auto& value)
   {
      const auto [end, error] = std::from_chars(field.data(), field.data() + field.size(), value, 16);
      return (error == std::errc()) && (end == field.data() + field.size());
   };
   if (fields.empty() || !parseHex(fields[0], key))
   {
      return false;
   }
   if ((fields.size() == 2) && (fields[1] == no_box))
   {
      entry.box.reset();
      return true;
   }
   constexpr std::size_t box_fields = 7;
   if (fields.size() != box_fields)
   {
      return false;
   }
   std::array<float, 6> values{};
   for (std::size_t i = 0; i < values.size(); ++i)
   {
      std::uint32_t bits = 0;
      if (!parseHex(fields[i + 1], bits))
      {
         return false;
      }
      values[i] = std::bit_cast<float>(bits);
   }
   entry.box = Bounds{{values[0], values[1], values[2]}, {values[3], values[4], values[5]}};
   return true;
}
}  // namespace

void MeasuredBoxCache::open(const std::filesystem::path& file)
{
   _file = file;
   _entries.clear();
   read(makeStamp());
}

std::optional<std::uint64_t> MeasuredBoxCache::keyOf(const GeneratedScene& code)
{
   if (!code.volumes.empty())
   {
      return std::nullopt;
   }
   auto hash = fnv_offset;
   hashPiece(hash, std::as_bytes(std::span(code.code)));
   hashPiece(hash, std::as_bytes(std::span(code.parameters)));
   for (const auto& image : code.images)
   {
      hashPiece(hash, image ? std::as_bytes(std::span(*image)) : std::span<const std::byte>());
   }
   return hash;
}

const MeasuredBoxCache::Entry* MeasuredBoxCache::find(std::uint64_t key) const
{
   const auto found = _entries.find(key);
   return (found != _entries.end()) ? &found->second : nullptr;
}

void MeasuredBoxCache::store(std::uint64_t key, const Entry& entry)
{
   if (_file.empty())
   {
      return;
   }
   _entries[key] = entry;
   // one short line per measured object; a failed write only means it is measured again next time
   std::ofstream file(_file, std::ios::app | std::ios::binary);
   file << formatEntry(key, entry) << '\n';
}

void MeasuredBoxCache::read(const std::string& stamp)
{
   std::ifstream file(_file, std::ios::binary);
   std::string line;
   if (!file || !std::getline(file, line) || (line != stamp))
   {
      rewrite(stamp);
      return;
   }
   std::vector<std::pair<std::uint64_t, Entry>> lines;
   while (std::getline(file, line))
   {
      std::uint64_t key = 0;
      Entry entry;
      if (parseEntry(line, key, entry))
      {
         lines.emplace_back(key, entry);
      }
   }
   file.close();
   const auto keep_from = (lines.size() > max_kept_boxes) ? (lines.size() - max_kept_boxes / 2) : 0;
   for (auto i = keep_from; i < lines.size(); ++i)
   {
      _entries[lines[i].first] = lines[i].second;
   }
   if (keep_from > 0)
   {
      rewrite(stamp);
   }
}

void MeasuredBoxCache::rewrite(const std::string& stamp) const
{
   std::ofstream file(_file, std::ios::trunc | std::ios::binary);
   file << stamp << '\n';
   for (const auto& [key, entry] : _entries)
   {
      file << formatEntry(key, entry) << '\n';
   }
}
