#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "ClippingStore.h"
#include "HalStorage.h"

namespace {
class ClippingStoreTest : public ::testing::Test {
 protected:
  void SetUp() override {
    testRoot = (std::filesystem::temp_directory_path() / "varagh-clipping-store-").string() +
               ::testing::UnitTest::GetInstance()->current_test_info()->name();
    std::filesystem::remove_all(testRoot);
    std::filesystem::create_directories(testRoot);
    load();
  }
  void TearDown() override { std::filesystem::remove_all(testRoot); }

  static bool load() { return CLIPPINGS.loadForBook("/book.epub", "Titel", "Autor", "epub"); }
  static bool add(const std::string& text) {
    return CLIPPINGS.addClipping(1, 2, 2, 10, 0, 3, 4, "Kapitel", 0, text, UINT16_MAX, 7) ==
           ClippingStore::AddResult::Added;
  }
  static std::string text(const size_t index) {
    std::string out;
    CLIPPINGS.readClippingText(index, out);
    return out;
  }
  static std::filesystem::path storeFile() {
    for (const auto& entry : std::filesystem::directory_iterator(testRoot + "/.crosspoint/clippings")) {
      if (entry.path().extension() == ".bin") return entry.path();
    }
    return {};
  }
};

TEST_F(ClippingStoreTest, NotesFollowTheirHighlight) {
  for (const char* t : {"eins", "zwei", "drei"}) ASSERT_TRUE(add(t));
  ASSERT_TRUE(CLIPPINGS.setNote(1, "Notiz ä"));
  ASSERT_TRUE(CLIPPINGS.setNote(2, "یادداشت"));
  ASSERT_TRUE(load());
  EXPECT_EQ(CLIPPINGS.clippingAt(0)->note, "");
  EXPECT_EQ(CLIPPINGS.clippingAt(1)->note, "Notiz ä");
  ASSERT_TRUE(CLIPPINGS.removeClippingAt(1));
  ASSERT_TRUE(CLIPPINGS.setNote(0, "neu"));
  ASSERT_TRUE(load());
  ASSERT_EQ(CLIPPINGS.clippingCount(), 2u);
  EXPECT_EQ(text(1), "drei");
  EXPECT_EQ(CLIPPINGS.clippingAt(1)->note, "یادداشت");
  EXPECT_EQ(CLIPPINGS.clippingAt(0)->note, "neu");
  ASSERT_TRUE(CLIPPINGS.setNote(0, ""));
  ASSERT_TRUE(load());
  EXPECT_EQ(CLIPPINGS.clippingAt(0)->note, "");
}

TEST_F(ClippingStoreTest, PowerLossDuringASaveKeepsOldHighlights) {
  ASSERT_TRUE(add("eins"));
  const auto file = storeFile();
  std::filesystem::rename(file, file.string() + ".bak");
  ASSERT_TRUE(load());
  ASSERT_TRUE(add("zwei"));
  ASSERT_TRUE(load());
  EXPECT_EQ(CLIPPINGS.clippingCount(), 2u);
  EXPECT_EQ(text(0), "eins");
}

TEST_F(ClippingStoreTest, DamagedFileIsKeptAside) {
  ASSERT_TRUE(add("eins"));
  ASSERT_TRUE(add("zwei"));
  const auto file = storeFile();
  std::filesystem::resize_file(file, std::filesystem::file_size(file) - 2);
  EXPECT_FALSE(load());
  ASSERT_TRUE(add("drei"));
  EXPECT_TRUE(std::filesystem::exists(file.string() + ".damaged"));
  ASSERT_TRUE(load());
  EXPECT_EQ(text(0), "eins");
  EXPECT_EQ(text(1), "drei");
}

TEST_F(ClippingStoreTest, DeletedHighlightsStayDeleted) {
  ASSERT_TRUE(add("eins"));
  const auto file = storeFile();
  std::filesystem::copy_file(file, file.string() + ".bak");
  CLIPPINGS.clearAll();
  ASSERT_TRUE(load());
  EXPECT_FALSE(CLIPPINGS.hasClippings());
}
}  // namespace
