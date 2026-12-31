#include "check.h"
#include "core/textmatch.h"

TEST_CASE(findPutsTheThingWithThatNameFirst)
{
   const auto box = textmatch::score("box", "Box", "shape");
   const auto rounded = textmatch::score("box", "Rounded box", "shape");
   const auto tagged = textmatch::score("box", "Crate", "wooden box");
   CHECK(box > rounded);
   CHECK(rounded > tagged);
   CHECK(tagged.has_value());
}

TEST_CASE(findNeedsEveryTypedWordInAnyOrderAndCase)
{
   CHECK(textmatch::score("PRINT 3d", "STL for 3D printing...", "slicer").has_value());
   CHECK(!textmatch::score("print cheese", "STL for 3D printing...", "slicer").has_value());
}
