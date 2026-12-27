#include <HalStorage.h>
#include <JPEGDEC.h>
#include <JpegToBmpConverter.h>
#include <PngToBmpConverter.h>
#include <gtest/gtest.h>

#include <fstream>
#include <iterator>

namespace {
struct Output : Print {
  std::vector<uint8_t> bytes;
  size_t room = SIZE_MAX;
  size_t write(uint8_t value) override {
    if (bytes.size() >= room) return 0;
    bytes.push_back(value);
    return 1;
  }
  // Share of white in a square of a top-down 1-bit BMP, in 0..255.
  int shade(int x0, int y0, int size) const {
    const int stride = (bytes[18] + bytes[19] * 256 + 31) / 32 * 4;
    int white = 0;
    for (int y = y0; y < y0 + size; ++y)
      for (int x = x0; x < x0 + size; ++x) white += bytes[62 + y * stride + x / 8] >> (7 - x % 8) & 1;
    return white * 255 / (size * size);
  }
};

class CoverBmpTest : public testing::Test {
 protected:
  void SetUp() override {
    fakeheap::reset();
    Storage.reset();
    jpegdec_test::reset();
  }
  HalFile load(const char* path) {
    std::ifstream in(path, std::ios::binary);
    Storage.put("cover", {std::istreambuf_iterator<char>(in), {}});
    HalFile file;
    Storage.openFileForRead("T", "cover", file);
    return file;
  }
};
}  // namespace

// The rows cut off at the top still feed the PNG filters of the rows below.
TEST_F(CoverBmpTest, PngCutAtTheTopKeepsItsShades) {
  auto file = load(COVER_DIR "/slope.png");
  Output out;
  ASSERT_TRUE(PngToBmpConverter::pngFileTo1BitBmpStreamWithSize(file, out, 96, 96));
  ASSERT_EQ(out.bytes.size(), 62u + 12u * 96u);
  // 96 rows from the middle of 384: rows 144 to 239, shade 2/3 of the row.
  for (int y = 0; y < 96; y += 16) EXPECT_NEAR(out.shade(16, y, 16), (144 + y + 8) * 2 / 3, 14) << y;
}

TEST_F(CoverBmpTest, FullCardFailsTheConversion) {
  auto file = load(COVER_DIR "/slope.png");
  Output out;
  out.room = 500;
  EXPECT_FALSE(PngToBmpConverter::pngFileTo1BitBmpStreamWithSize(file, out, 96, 96));
}

TEST_F(CoverBmpTest, ProgressiveJpegKeepsItsDetail) {
  jpegdec_test::width = 200;
  jpegdec_test::height = 304;
  auto file = load(CHECKS_JPEG);
  Output out;
  ASSERT_TRUE(JpegToBmpConverter::jpegFileTo1BitBmpStreamWithSize(file, out, 200, 304));
  // Checks of 8 pixels, 60 apart; the 1/8 size decode shows the same, so compare two halves of one check too.
  EXPECT_GT(out.shade(104, 96, 8), out.shade(96, 96, 8) + 30);
  EXPECT_NEAR(out.shade(104, 96, 4), out.shade(108, 100, 4), 70);
}
