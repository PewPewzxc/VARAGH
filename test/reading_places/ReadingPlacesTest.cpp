#include <gtest/gtest.h>

#include "activities/reader/ReadingPlaces.h"

TEST(ReadingPlaces, BackReturnsThroughTheLinksNewestFirst) {
  ReadingPlaces places;
  EXPECT_FALSE(places.popLink());
  for (int page = 0; page < 5; page++) places.pushLink({1, page});
  EXPECT_EQ(places.popLink()->pageNumber, 4);
  EXPECT_EQ(places.popLink()->pageNumber, 3);
  EXPECT_EQ(places.popLink()->pageNumber, 2);
  EXPECT_FALSE(places.hasLink());
}

TEST(ReadingPlaces, ANotesOwnWayBackIsNotANewStep) {
  ReadingPlaces places;
  places.pushLink({1, 7});   // tapped the note number
  places.pushLink({9, 0});   // tapped the arrow in the note
  places.linkLandedOn({1, 7});
  EXPECT_FALSE(places.hasLink());

  places.pushLink({1, 7});
  places.linkLandedOn({9, 0});
  EXPECT_TRUE(places.hasLink());
}

TEST(ReadingPlaces, JumpsInARowKeepThePageThatWasRead) {
  ReadingPlaces places;
  places.pushLink({1, 1});
  places.jumpedFrom({2, 5});
  EXPECT_FALSE(places.hasLink());
  places.jumpedFrom({4, 0});  // looked, did not read, jumped again
  EXPECT_EQ(places.previous()->spineIndex, 2);
  places.pageTurned();
  places.jumpedFrom({6, 3});
  EXPECT_EQ(places.previous()->spineIndex, 6);
}

TEST(ReadingPlaces, GoingBackSwapsThePages) {
  ReadingPlaces places;
  EXPECT_FALSE(places.swapPrevious({3, 3}));
  places.jumpedFrom({2, 5});
  EXPECT_EQ(places.swapPrevious({8, 1})->spineIndex, 2);
  EXPECT_EQ(places.swapPrevious({2, 5})->spineIndex, 8);
  places.jumpedFrom({8, 1});
  EXPECT_EQ(places.previous()->spineIndex, 8);
}

TEST(ReadingPlaces, BackAfterReadingOnBehindALinkKeepsThatPage) {
  ReadingPlaces places;
  places.pushLink({1, 7});
  EXPECT_EQ(places.returnFrom({9, 0})->pageNumber, 7);
  EXPECT_FALSE(places.previous());  // only looked

  places.pushLink({1, 7});
  places.pageTurned();
  EXPECT_EQ(places.returnFrom({9, 40})->spineIndex, 1);
  ASSERT_TRUE(places.previous());
  EXPECT_EQ(places.previous()->pageNumber, 40);
  EXPECT_FALSE(places.returnFrom({1, 7}));
}

TEST(ReadingPlaces, SurvivesSleepAndRejectsBrokenFiles) {
  ReadingPlaces places;
  uint8_t data[ReadingPlaces::MAX_ENCODED_SIZE];
  EXPECT_EQ(places.encode(data), 0u);
  places.jumpedFrom({300, 512, 70000});
  places.pushLink({2, 5});
  const size_t size = places.encode(data);
  ReadingPlaces loaded;
  ASSERT_TRUE(loaded.decode(data, size, 301));
  EXPECT_EQ(loaded.previous()->spineIndex, 300);
  EXPECT_EQ(loaded.previous()->pageNumber, 512);
  EXPECT_EQ(loaded.previous()->textOffset, 70000u);
  EXPECT_EQ(loaded.newestLink().pageNumber, 5);
  EXPECT_EQ(loaded.newestLink().textOffset, ReadingPlace::NO_TEXT_OFFSET);

  EXPECT_FALSE(loaded.decode(data, size, 300));  // the book has fewer parts now
  EXPECT_FALSE(loaded.hasLink());
  EXPECT_FALSE(loaded.decode(data, size - 1, 301));
  data[1] = 0x7f;
  EXPECT_FALSE(loaded.decode(data, size, 301));
}

TEST(CapUnfinishedPercent, OnlyTheLastPageMayShowOneHundred) {
  EXPECT_FLOAT_EQ(capUnfinishedPercent(50.0f, 0), 50.0f);
  EXPECT_FLOAT_EQ(capUnfinishedPercent(99.4f, 0), 99.4f);
  EXPECT_FLOAT_EQ(capUnfinishedPercent(99.6f, 0), 99.0f);
  EXPECT_FLOAT_EQ(capUnfinishedPercent(99.6f, 1), 99.6f);
  EXPECT_FLOAT_EQ(capUnfinishedPercent(100.0f, 2), 99.99f);
}
