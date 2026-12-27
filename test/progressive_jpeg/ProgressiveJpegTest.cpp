#include <GfxRenderer.h>
#include <HalStorage.h>
#include <JPEGDEC.h>
#include <JpegToFramebufferConverter.h>
#include <ProgressiveJpeg.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

namespace {
constexpr int WIDTH = 200, HEIGHT = 304;
int expected(int x, int y) { return 40 + x / 2 + ((x / 8 + y / 8) % 2 ? 60 : 0); }

class ProgressiveJpegTest : public testing::Test {
 protected:
  void SetUp() override {
    fakeheap::reset();
    Storage.reset();
    jpegdec_test::reset();
    std::ifstream in(JPEG_FIXTURE, std::ios::binary);
    jpeg.assign(std::istreambuf_iterator<char>(in), {});
    ASSERT_FALSE(jpeg.empty());
    Storage.put("a.jpg", jpeg);
  }
  void TearDown() override { EXPECT_TRUE(fakeheap::live.empty()); }

  bool decode(int w, int h, GrayPicture& out) {
    FsFile file;
    return Storage.openFileForRead("T", "a.jpg", file) && decodeProgressiveJpeg(file, w, h, out);
  }
  std::vector<uint8_t> jpeg;
};
}  // namespace

TEST_F(ProgressiveJpegTest, FullSizeKeepsDetail) {
  GrayPicture picture;
  ASSERT_TRUE(decode(WIDTH, HEIGHT, picture));
  ASSERT_EQ(picture.width, WIDTH);
  ASSERT_EQ(picture.height, HEIGHT);
  for (int y = 4; y < HEIGHT; y += 8)
    for (int x = 4; x < WIDTH; x += 8) EXPECT_NEAR(picture.pixels[y * WIDTH + x], expected(x, y), 12) << x << "," << y;
}

TEST_F(ProgressiveJpegTest, PicksTheSmallestScaleThatCoversTheTarget) {
  GrayPicture picture;
  ASSERT_TRUE(decode(90, 140, picture));
  EXPECT_EQ(picture.width, WIDTH / 2);
  EXPECT_NEAR(picture.pixels[2 * (WIDTH / 2) + 6], expected(12, 4), 12);
}

TEST_F(ProgressiveJpegTest, NothingComesBackWhenItCannotDecode) {
  GrayPicture picture;
  fakeheap::external.free = 1024 * 1024;
  EXPECT_FALSE(decode(WIDTH, HEIGHT, picture));
  fakeheap::reset();
  jpeg.resize(jpeg.size() / 2);
  Storage.put("a.jpg", jpeg);
  EXPECT_FALSE(decode(WIDTH, HEIGHT, picture));
  EXPECT_FALSE(picture.pixels);
}

// Enlarged pictures go through the blending code in 16-row blocks; the cache must hold the checks without seams.
TEST_F(ProgressiveJpegTest, EnlargedPictureIsDrawnAndCached) {
  jpegdec_test::width = WIDTH;
  jpegdec_test::height = HEIGHT;
  jpegdec_test::type = JPEG_MODE_PROGRESSIVE;
  GfxRenderer renderer;
  RenderConfig config{};
  config.maxWidth = 300;
  config.maxHeight = 456;
  config.useExactDimensions = true;
  config.useDithering = true;
  config.cachePath = "a.pxj";
  JpegToFramebufferConverter converter;
  ASSERT_TRUE(converter.decodeToFramebuffer("a.jpg", renderer, config));
  const auto cache = Storage.bytes("a.pxj");
  ASSERT_EQ(cache.size(), 4u + 75u * 456u);
  // Each check is 12x12 now. The dither over its middle 8x8 must average to its shade.
  for (int cy = 0; cy < HEIGHT / 8; ++cy) {
    for (int cx = 0; cx < WIDTH / 8; ++cx) {
      int sum = 0;
      for (int y = cy * 12 + 2; y < cy * 12 + 10; ++y)
        for (int x = cx * 12 + 2; x < cx * 12 + 10; ++x) sum += cache[4 + y * 75 + x / 4] >> (6 - x % 4 * 2) & 3;
      EXPECT_NEAR(sum * 85 / 64, expected(cx * 8 + 4, cy * 8 + 4), 40) << cx << "," << cy;
    }
  }
}
