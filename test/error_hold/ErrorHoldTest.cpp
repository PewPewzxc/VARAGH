#include <gtest/gtest.h>

#include "ErrorHold.h"

using Hold = ErrorHold<2, 16>;

TEST(ErrorHold, KeepsLinesInOrderWithoutTheNewline) {
  Hold hold;
  hold.hold("first\n", 100);
  hold.hold("second", 200);
  Hold::Entry out[2];
  size_t dropped = 99;
  ASSERT_EQ(hold.take(out, &dropped), 2u);
  EXPECT_STREQ(out[0].text, "first");
  EXPECT_EQ(out[0].freeHeap, 100u);
  EXPECT_STREQ(out[1].text, "second");
  EXPECT_EQ(dropped, 0u);
  EXPECT_FALSE(hold.pending());
}

TEST(ErrorHold, CountsLinesPastTheLimitAndCutsLongOnes) {
  Hold hold;
  hold.hold("a line that is far too long", 1);
  hold.hold("b", 2);
  hold.hold("c", 3);
  hold.hold("d", 4);
  EXPECT_TRUE(hold.pending());
  Hold::Entry out[2];
  size_t dropped = 0;
  ASSERT_EQ(hold.take(out, &dropped), 2u);
  EXPECT_STREQ(out[0].text, "a line that is ");  // 15 characters + the end marker
  EXPECT_EQ(dropped, 2u);
  EXPECT_EQ(hold.take(out, &dropped), 0u);
  EXPECT_EQ(dropped, 0u);
}
