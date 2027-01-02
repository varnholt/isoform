#include "core/differencecoder.h"

#include <algorithm>
#include <bit>
#include <functional>
#include <queue>
#include <utility>

namespace differencecoder
{
namespace
{
constexpr uint32_t single_symbols = 16;  // numbers below this have a symbol of their own
constexpr int first_range_bits = 5;      // the range after them: 16 to 31
constexpr std::size_t table_size = std::size_t{1} << longest_code;
constexpr std::size_t header_size = static_cast<std::size_t>(groups) * symbols;

/// \brief a number as the symbol that gets a code, and bits that follow as they are.
struct Split
{
   int symbol = 0;
   uint32_t rest = 0;
   int rest_bits = 0;
};

uint32_t zigzag(int32_t value)
{
   return (static_cast<uint32_t>(value) << 1) ^ static_cast<uint32_t>(value >> 31);
}

int32_t unzigzag(uint32_t value)
{
   return static_cast<int32_t>(value >> 1) ^ -static_cast<int32_t>(value & 1);
}

// a range holds the numbers with the same length in bits and the same second highest bit
Split split(int32_t value)
{
   const uint32_t number = zigzag(value);
   if (number < single_symbols)
   {
      return {.symbol = static_cast<int>(number)};
   }
   const int bits = std::bit_width(number);
   const int rest_bits = bits - 2;
   const auto second = static_cast<int>((number >> rest_bits) & 1u);
   return {
      .symbol = static_cast<int>(single_symbols) + ((bits - first_range_bits) * 2) + second,
      .rest = number & ((1u << rest_bits) - 1u),
      .rest_bits = rest_bits
   };
}

int restBits(int symbol)
{
   const int range = symbol - static_cast<int>(single_symbols);
   return (range < 0) ? 0 : ((range / 2) + first_range_bits - 2);
}

int32_t join(int symbol, uint32_t rest)
{
   const int range = symbol - static_cast<int>(single_symbols);
   if (range < 0)
   {
      return unzigzag(static_cast<uint32_t>(symbol));
   }
   return unzigzag(((2u | static_cast<uint32_t>(range & 1)) << restBits(symbol)) | rest);
}

/// \brief Huffman code lengths; counts are flattened until no code is too long.
std::array<unsigned char, symbols> codeLengths(std::array<uint64_t, symbols> counts)
{
   while (true)
   {
      using Node = std::pair<uint64_t, int>;
      std::priority_queue<Node, std::vector<Node>, std::greater<>> open;
      std::vector<int> parents(symbols, -1);
      for (int symbol = 0; symbol < symbols; ++symbol)
      {
         if (counts[symbol] > 0)
         {
            open.emplace(counts[symbol], symbol);
         }
      }
      std::array<unsigned char, symbols> lengths{};
      if (open.size() == 1)
      {
         lengths[open.top().second] = 1;
      }
      if (open.size() < 2)
      {
         return lengths;
      }
      while (open.size() > 1)
      {
         const auto a = open.top();
         open.pop();
         const auto b = open.top();
         open.pop();
         const auto joined = static_cast<int>(parents.size());
         parents.push_back(-1);
         parents[a.second] = joined;
         parents[b.second] = joined;
         open.emplace(a.first + b.first, joined);
      }
      int longest = 0;
      for (int symbol = 0; symbol < symbols; ++symbol)
      {
         int length = 0;
         for (int node = parents[symbol]; node >= 0; node = parents[node])
         {
            ++length;
         }
         lengths[symbol] = static_cast<unsigned char>(length);
         longest = std::max(longest, length);
      }
      if (longest <= longest_code)
      {
         return lengths;
      }
      for (auto& count : counts)
      {
         count = (count > 0) ? (count / 2 + 1) : 0;
      }
   }
}

/// \brief numbers the codes by length, lowest bit first as they are read; nothing when the lengths cannot be right.
std::optional<std::array<uint16_t, symbols>> codesOf(const std::array<unsigned char, symbols>& lengths)
{
   std::array<uint16_t, symbols> codes{};
   uint32_t next = 0;
   for (int length = 1; length <= longest_code; ++length)
   {
      next <<= 1;
      for (int symbol = 0; symbol < symbols; ++symbol)
      {
         if (lengths[symbol] != length)
         {
            continue;
         }
         if (next >= (1u << length))
         {
            return std::nullopt;
         }
         uint32_t turned = 0;
         for (int bit = 0; bit < length; ++bit)
         {
            turned |= ((next >> bit) & 1u) << (length - 1 - bit);
         }
         codes[symbol] = static_cast<uint16_t>(turned);
         ++next;
      }
   }
   return codes;
}
}  // namespace

void Writer::count(int group, int32_t value)
{
   ++_counts[group][split(value).symbol];
}

void Writer::startWriting()
{
   _writing = true;
   for (int group = 0; group < groups; ++group)
   {
      _lengths[group] = codeLengths(_counts[group]);
      _codes[group] = codesOf(_lengths[group]).value_or(std::array<uint16_t, symbols>{});
      _bytes.append(reinterpret_cast<const char*>(_lengths[group].data()), _lengths[group].size());
   }
}

void Writer::put(uint64_t bits, int count)
{
   _waiting |= bits << _waiting_bits;
   _waiting_bits += count;
   while (_waiting_bits >= 8)
   {
      _bytes.push_back(static_cast<char>(_waiting & 0xff));
      _waiting >>= 8;
      _waiting_bits -= 8;
   }
}

void Writer::write(int group, int32_t value)
{
   if (!_writing)
   {
      startWriting();
   }
   const auto parts = split(value);
   put(_codes[group][parts.symbol], _lengths[group][parts.symbol]);
   put(parts.rest, parts.rest_bits);
}

std::string Writer::finish()
{
   if (!_writing)
   {
      startWriting();
   }
   if (_waiting_bits > 0)
   {
      put(0, 8 - _waiting_bits);
   }
   return std::move(_bytes);
}

std::optional<Reader> Reader::open(std::string_view bytes)
{
   if (bytes.size() < header_size)
   {
      return std::nullopt;
   }
   Reader reader;
   reader._bytes = bytes.substr(header_size);
   reader._table.resize(groups * table_size);
   for (int group = 0; group < groups; ++group)
   {
      std::array<unsigned char, symbols> lengths{};
      const auto stored = bytes.substr(static_cast<std::size_t>(group) * symbols, symbols);
      std::transform(stored.begin(), stored.end(), lengths.begin(), [](char length) { return static_cast<unsigned char>(length); });
      const auto codes = codesOf(lengths);
      if (!codes || (*std::max_element(lengths.begin(), lengths.end()) > longest_code))
      {
         return std::nullopt;
      }
      for (int symbol = 0; symbol < symbols; ++symbol)
      {
         if (lengths[symbol] == 0)
         {
            continue;
         }
         for (std::size_t bits = (*codes)[symbol]; bits < table_size; bits += std::size_t{1} << lengths[symbol])
         {
            reader._table[group * table_size + bits] = {static_cast<unsigned char>(symbol), lengths[symbol]};
         }
      }
   }
   return reader;
}

void Reader::fill()
{
   while ((_waiting_bits <= 56) && (_at < _bytes.size()))
   {
      _waiting |= static_cast<uint64_t>(static_cast<unsigned char>(_bytes[_at++])) << _waiting_bits;
      _waiting_bits += 8;
   }
}

int32_t Reader::read(int group)
{
   fill();
   const auto entry = _table[group * table_size + (_waiting & (table_size - 1))];
   const int rest_bits = restBits(entry.symbol);
   if (_damaged || (entry.length == 0) || (entry.length + rest_bits > _waiting_bits))
   {
      _damaged = true;
      return 0;
   }
   _waiting >>= entry.length;
   const auto rest = static_cast<uint32_t>(_waiting & ((uint64_t{1} << rest_bits) - 1u));
   _waiting >>= rest_bits;
   _waiting_bits -= entry.length + rest_bits;
   return join(entry.symbol, rest);
}

bool Reader::finished() const
{
   return !_damaged && (_at == _bytes.size()) && (_waiting_bits < 8);
}
}  // namespace differencecoder
