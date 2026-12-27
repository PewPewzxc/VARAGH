#include <TxtLayout.h>
#include <gtest/gtest.h>

#include <vector>

namespace {
size_t wrap(const std::string& line, const size_t width) {
  return TxtLayout::wrapPosition(line, [width](const std::string& piece) { return piece.size() <= width; });
}

std::vector<std::string> chapters(const std::string& text) {
  std::vector<std::string> names;
  TxtLayout::ChapterFinder finder;
  for (size_t start = 0; start <= text.size();) {
    const size_t end = std::min(text.find('\n', start), text.size());
    TxtLayout::Chapter found;
    if (finder.addLine(std::string_view(text).substr(start, end - start), static_cast<uint32_t>(start), found)) {
      names.push_back(text.substr(found.offset, found.length));
    }
    start = end + 1;
  }
  return names;
}
using Names = std::vector<std::string>;
}  // namespace

TEST(TxtLayout, WrapsAtTheLastSpaceThatFits) {
  EXPECT_EQ(wrap("one two three", 8), 7u);
  EXPECT_EQ(wrap("one two three", 7), 7u);
  EXPECT_EQ(wrap("one two", 20), 7u);
  EXPECT_EQ(wrap(" one two", 5), 4u);
}

TEST(TxtLayout, CutsAWordThatIsTooLongBetweenCharacters) {
  EXPECT_EQ(wrap("abcdefgh ij", 5), 5u);
  EXPECT_EQ(wrap("سلامسلام", 5), 4u);  // two bytes a letter
  EXPECT_EQ(wrap("س", 1), 2u);         // at least one letter
}

TEST(TxtLayout, FindsNamedChaptersInThreeLanguages) {
  EXPECT_EQ(chapters("CHAPTER I. Down the Rabbit-Hole\n\nAlice was tired.\n\nChapter Two\n\nCurious"),
            (Names{"CHAPTER I. Down the Rabbit-Hole", "Chapter Two"}));
  EXPECT_EQ(chapters("Vorwort\n\nText.\n\nErstes\n\nKapitel 2: Das Schloss\nEr kam.\nTeil 3\n"),
            (Names{"Vorwort", "Kapitel 2: Das Schloss", "Teil 3"}));
  EXPECT_EQ(chapters("مقدمه\nمتن کتاب.\nفصل اول\nمتن.\nبخش دوم\n\nفصل ۳ - دریا\n"),
            (Names{"مقدمه", "فصل اول", "بخش دوم", "فصل ۳ - دریا"}));
}

TEST(TxtLayout, FindsNumberedHeadingsOnlyBetweenEmptyLines) {
  EXPECT_EQ(chapters("Title\n\n1\n\nText.\n\nIV.\n\nText.\n\n3. The Storm\n\nText.\n\n۱۲\n\nمتن"),
            (Names{"1", "IV.", "3. The Storm", "۱۲"}));
  EXPECT_EQ(chapters("Buy:\n\n1. Milk\n2. Bread\n\n3. Eat it all.\n\n1984 was a year\n\nI\nwent home"), Names{});
}

TEST(TxtLayout, RunningTextIsNoHeading) {
  EXPECT_EQ(chapters("He had read the whole\nchapter twice and the\nbook one had\n\nPart of me wanted to go.\n\n"
                     "Book lovers,\n\nفصل"),
            Names{});
}
