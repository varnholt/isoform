#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "core/differencecoder.h"

namespace
{
// few large numbers among many small ones, as a prediction misses them
std::vector<int32_t> sampleNumbers()
{
   std::vector<int32_t> numbers{0, std::numeric_limits<int32_t>::max(), std::numeric_limits<int32_t>::min(), -1, 1, 7, -8, 8, 15, 16, -16};
   uint32_t random = 1;
   for (int i = 0; i < 20000; ++i)
   {
      random = random * 1664525u + 1013904223u;
      numbers.push_back(static_cast<int32_t>(random) >> ((random % 7 == 0) ? 8 : 30));
   }
   return numbers;
}

int groupOf(std::size_t i)
{
   return static_cast<int>(i % 5) * 3;
}
}  // namespace

TEST_CASE(packed_differences_come_back)
{
   const auto numbers = sampleNumbers();
   differencecoder::Writer writer;
   for (std::size_t i = 0; i < numbers.size(); ++i)
   {
      writer.count(groupOf(i), numbers[i]);
   }
   for (std::size_t i = 0; i < numbers.size(); ++i)
   {
      writer.write(groupOf(i), numbers[i]);
   }
   const auto bytes = writer.finish();
   CHECK(bytes.size() < numbers.size() * 2);

   auto reader = differencecoder::Reader::open(bytes);
   CHECK(reader.has_value());
   bool same = true;
   for (std::size_t i = 0; i < numbers.size(); ++i)
   {
      same = (reader->read(groupOf(i)) == numbers[i]) && same;
   }
   CHECK(same);
   CHECK(reader->finished());

   // a cut file is noticed, and so is one whose codes cannot be right
   auto cut = differencecoder::Reader::open(std::string_view(bytes).substr(0, bytes.size() - 10));
   for (std::size_t i = 0; i < numbers.size(); ++i)
   {
      cut->read(groupOf(i));
   }
   CHECK(!cut->finished());
   CHECK(!differencecoder::Reader::open(std::string(bytes.size(), '\1')).has_value());
   CHECK(!differencecoder::Reader::open("").has_value());
}
