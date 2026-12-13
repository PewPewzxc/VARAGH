#include <BookText.h>
#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

std::vector<BookTextMatch> search(const std::string& html, const std::string& query, const size_t max = 50) {
  std::vector<BookTextMatch> matches;
  ChapterTextSearch reader(query, 3, matches, max);
  reader.write(reinterpret_cast<const uint8_t*>(html.data()), html.size());
  reader.finish();
  return matches;
}

std::string footnote(const std::string& html, const std::string& anchor) {
  FootnoteTextReader reader(anchor);
  // One byte at a time, as a chapter may arrive in pieces.
  for (const char c : html) {
    if (reader.write(static_cast<uint8_t>(c)) == 0) break;
  }
  return reader.take();
}

}  // namespace

TEST(BookTextSearch, CountsOffsetsLikeThePageBuilder) {
  const auto matches = search(
      "<html><head><title>fox</title><style>.fox{}</style></head><body><p>A&amp;B <b>caf\xC3\xA9</b> &#8212; fox</p>",
      "FOX");
  ASSERT_EQ(matches.size(), 1U);
  EXPECT_EQ(matches[0].offset, 11U);
  EXPECT_EQ(matches[0].spineIndex, 3);
  EXPECT_EQ(matches[0].snippet, "A&B caf\xC3\xA9 \xE2\x80\x94 fox");
}

TEST(BookTextSearch, MatchesAcrossTagsAndLineBreaksButNotParagraphs) {
  EXPECT_EQ(search("<p>the old\r\n    <i>ma</i>n sat</p>", "old man").size(), 1U);
  EXPECT_EQ(search("<p>the old</p><p>man sat</p>", "oldman").size(), 0U);
  EXPECT_EQ(search("<a title=\"a > fox\">no</a><!-- fox > fox --><p>fox</p>", "fox").size(), 1U);
}

TEST(BookTextSearch, FoldsCapitalsQuotesAndPersianSpellings) {
  EXPECT_EQ(search("<p>\xC3\x9C" "ber uns</p>", "\xC3\xBC" "ber").size(), 1U);
  EXPECT_EQ(search("<p>don\xE2\x80\x99t</p>", "don't").size(), 1U);
  // Book: Arabic kaf and ye with a half space; query: Persian letters without it.
  EXPECT_EQ(search("<p>\xD9\x83\xD8\xAA\xD8\xA7\xD8\xA8\xE2\x80\x8C\xD9\x87\xD8\xA7\xD9\x8A</p>",
                   "\xDA\xA9\xD8\xAA\xD8\xA7\xD8\xA8\xD9\x87\xD8\xA7\xDB\x8C")
                .size(),
            1U);
}

TEST(BookTextSearch, StopsAtTheLimitAndHandlesEmptyQueries) {
  EXPECT_EQ(search("<p>cat cat cat cat</p>", "cat", 2).size(), 2U);
  EXPECT_EQ(search("<p>cat</p>", "  ").size(), 0U);
  EXPECT_EQ(search("<p>aaab</p>", "aab").size(), 1U);
}

TEST(FootnoteText, ReadsOnlyTheNoteOfABlockAnchor) {
  EXPECT_EQ(footnote("<ol><li id=\"a\"><p>One.</p></li><li id=\"b\"><p>Two <i>words</i>.</p><p>More.</p></li>"
                     "<li id=\"c\"><p>Three</p></li></ol>",
                     "b"),
            "Two words.\nMore.");
}

TEST(FootnoteText, ReadsToTheEndOfTheParagraphOfAnInlineAnchor) {
  EXPECT_EQ(footnote("<p><a id='n1'></a><a href='x'>1</a> See Homer.</p><p><a id='n2'/>2 Other.</p>", "n1"),
            "1 See Homer.");
  EXPECT_EQ(footnote("<p>x</p><a name='n2'/><p>2 Other.</p><p>no</p>", "n2"), "2 Other.");
}

TEST(FootnoteText, FollowsANumberThatStandsInItsOwnElement) {
  EXPECT_EQ(footnote("<dl><dt id='f1'>[1]</dt><dd>The note.</dd><dt>[2]</dt></dl>", "f1"), "[1]\nThe note.");
}

TEST(FootnoteText, IsEmptyWithoutATarget) {
  EXPECT_EQ(footnote("<p id='a'>text</p>", "missing"), "");
  EXPECT_EQ(footnote("<p id='a'>12</p>", "a"), "");
}
