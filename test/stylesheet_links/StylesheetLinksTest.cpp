#include <gtest/gtest.h>

#include "StylesheetLinks.h"

using Paths = std::vector<std::string>;

namespace {
Paths links(const std::string& xhtml, const std::string& href) {
  HalFile file;
  file.content = xhtml;
  return readStylesheetLinks(file, href);
}
}  // namespace

TEST(StylesheetLinksTest, ReadsTheHeadOnlyAndResolvesFromTheChapter) {
  const std::string xhtml =
      R"(<html><head><link rel="stylesheet" href="../Styles/a%20b.css?v=1"/><link rel="icon" href="x.png"/>)"
      R"(<link href="./c.css" rel="StyleSheet" type="text/css"/><link rel="alternate stylesheet" href="n.css"/></head>)"
      R"(<body><link rel="stylesheet" href="late.css"/></body></html>)";
  EXPECT_EQ(links(xhtml, "OEBPS/Text/ch1.xhtml"), (Paths{"OEBPS/Styles/a b.css", "OEBPS/Text/c.css"}));
  EXPECT_EQ(links("<html><head><link rel=\"stylesheet\" href=\"a.css\"/><title>x</head>", "ch.xhtml"), Paths{"a.css"});
  EXPECT_TRUE(links("", "ch.xhtml").empty());
}

TEST(StylesheetLinksTest, ChapterOfAJoinedBookUsesItsOwnSheets) {
  const std::string catalog = "0\tone/style.css\n1\ttwo/style.css\n0\tthree/style.css\n";
  EXPECT_EQ(chapterOnlyStylesheets({"two/style.css"}, catalog), Paths{"two/style.css"});
  // The same content twice counts once.
  EXPECT_EQ(chapterOnlyStylesheets({"three/style.css", "one/style.css"}, catalog), Paths{"three/style.css"});
  // All sheets, or none that the book has: the rules of the whole book.
  EXPECT_TRUE(chapterOnlyStylesheets({"two/style.css", "one/style.css"}, catalog).empty());
  EXPECT_TRUE(chapterOnlyStylesheets({"missing.css", "style.css"}, catalog).empty());
  EXPECT_TRUE(chapterOnlyStylesheets({"two/style.css"}, "").empty());
}
