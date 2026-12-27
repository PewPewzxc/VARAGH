#include <ImageZoomGeometry.h>
#include <gtest/gtest.h>

using namespace ImageZoomGeometry;

TEST(ImageZoomGeometry, FitsWithTheSameProportions) {
  EXPECT_EQ(fit({200, 100}, {480, 800}).width, 480);
  EXPECT_EQ(fit({200, 100}, {480, 800}).height, 240);
  EXPECT_EQ(fit({100, 400}, {480, 800}).width, 200);
  EXPECT_EQ(fit({0, 100}, {480, 800}).width, 0);
}

TEST(ImageZoomGeometry, NeverShowsAGapBesideALargePicture) {
  EXPECT_EQ(clampOrigin(30, 960, 480), 0);
  EXPECT_EQ(clampOrigin(-900, 960, 480), -480);
  EXPECT_EQ(clampOrigin(-900, 240, 480), 120);
}

TEST(ImageZoomGeometry, KeepsTheTappedPointInPlace) {
  EXPECT_EQ(zoomOrigin(0, 0, 960, 480, 0), -240);         // starts in the middle
  EXPECT_EQ(zoomOrigin(-240, 960, 1440, 480, 240), -480);  // the middle stays the middle
  EXPECT_EQ(zoomOrigin(0, 960, 1440, 480, 0), 0);
}
