#include <OpdsParser.h>
#include <gtest/gtest.h>

namespace {

constexpr char kMultiAuthorFeed[] = R"(<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom">
  <entry>
    <title>Book Title</title>
    <id>urn:booklore:book:90</id>
    <author><name>Main Author Name</name></author>
    <author><name>Translator Name</name></author>
    <link href="/api/v1/opds/90/download?fileId=691" rel="http://opds-spec.org/acquisition" type="application/epub+zip" title="EPUB"/>
  </entry>
</feed>)";

}  // namespace

TEST(OpdsParserTest, MultipleAuthorsKeepFirstAuthor) {
  OpdsEntry entries[MAX_OPDS_FEED_ENTRIES];
  OpdsParser parser(entries);

  ASSERT_TRUE(parser.parse(kMultiAuthorFeed, sizeof(kMultiAuthorFeed) - 1));
  ASSERT_EQ(parser.getEntryCount(), 1u);
  ASSERT_NE(parser.getEntry(0), nullptr);
  EXPECT_EQ(parser.getEntry(0)->author, "Main Author Name");
}

TEST(OpdsParserTest, SearchLinkInsideAnEntryIsNotItsTarget) {
  constexpr char feed[] =
      R"(<feed xmlns="http://www.w3.org/2005/Atom"><entry><title>Authors</title>)"
      R"(<link type="application/atom+xml" href="/authors"/>)"
      R"(<link rel="search" type="application/atom+xml" href="/search?q={searchTerms}"/></entry></feed>)";
  OpdsEntry entries[MAX_OPDS_FEED_ENTRIES];
  OpdsParser parser(entries);

  ASSERT_TRUE(parser.parse(feed, sizeof(feed) - 1));
  ASSERT_EQ(parser.getEntryCount(), 1u);
  EXPECT_EQ(parser.getEntry(0)->href, "/authors");
  EXPECT_EQ(parser.getSearchTemplate(), "/search?q={searchTerms}");
}
