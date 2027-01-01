#include "check.h"
#include "core/numbertext.h"

TEST_CASE(parseFloatReadsWholeNumbersAndFractions)
{
   float value = 0.0f;
   CHECK(parseFloat("12", value) && (value == 12.0f));
   CHECK(parseFloat("-0.5", value) && (value == -0.5f));
   CHECK(parseFloat("2.5e2", value) && (value == 250.0f));
}

TEST_CASE(parseFloatRefusesAnythingButANumber)
{
   float value = 0.0f;
   for (const auto* text : {"", " 1", "1 ", "+1", "1mm", "1,5", "abc"})
   {
      CHECK(!parseFloat(text, value));
   }
}
