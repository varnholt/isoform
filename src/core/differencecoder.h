#ifndef DIFFERENCECODER_H
#define DIFFERENCECODER_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// \brief packs whole numbers that are mostly small, such as what a prediction missed, into few bits.
///
/// Frequent numbers get short codes (Huffman). There is a set of codes for each group; the caller puts a number into a
/// group by what it knows before reading it, such as how large the numbers around it are.
namespace differencecoder
{
constexpr int groups = 16;
constexpr int symbols = 72;       //!< the smallest numbers, then ranges of larger ones
constexpr int longest_code = 12;  //!< bits

using CodeLengths = std::array<std::array<unsigned char, symbols>, groups>;  //!< 0: not used

class Writer
{
public:
   /// \brief counts a number. All are counted before the first is written, so that the codes suit them.
   void count(int group, int32_t value);
   void write(int group, int32_t value);

   /// \brief returns the codes' lengths and all that was written.
   std::string finish();

private:
   void startWriting();
   void put(uint64_t bits, int count);

   std::array<std::array<uint64_t, symbols>, groups> _counts{};
   CodeLengths _lengths{};
   std::array<std::array<uint16_t, symbols>, groups> _codes{};
   bool _writing = false;
   uint64_t _waiting = 0;
   int _waiting_bits = 0;
   std::string _bytes;
};

class Reader
{
public:
   /// \return nothing when the bytes are damaged
   static std::optional<Reader> open(std::string_view bytes);

   /// \brief returns the next number; 0 from damaged or missing data, which finished() tells.
   int32_t read(int group);

   /// \brief whether everything was read and nothing beyond it.
   bool finished() const;

private:
   struct Entry
   {
      unsigned char symbol = 0;
      unsigned char length = 0;  //!< 0: no code starts like this
   };

   void fill();

   std::vector<Entry> _table;  //!< for each group, by the next longest_code bits
   std::string_view _bytes;
   std::size_t _at = 0;
   uint64_t _waiting = 0;
   int _waiting_bits = 0;
   bool _damaged = false;
};
}  // namespace differencecoder

#endif  // DIFFERENCECODER_H
