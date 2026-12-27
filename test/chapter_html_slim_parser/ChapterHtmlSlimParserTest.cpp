#include <Epub/Page.h>
#include <GfxRenderer.h>
#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <string>

#define class struct
#define private public
#include "Epub/parsers/ChapterHtmlSlimParser.h"
#undef private
#undef class

#include <Epub.h>

namespace {

TEST(ParagraphIndentTest, DoesNotInventIndentWithoutSourceCss) {
  GfxRenderer renderer;

  for (const bool extraParagraphSpacing : {false, true}) {
    ParsedText paragraph(extraParagraphSpacing);
    EXPECT_EQ(paragraph.resolveFirstLineIndent(true, renderer, 0), 0);
  }
}

class ChapterHtmlSlimParserTest : public ::testing::TestWithParam<const char*> {
 protected:
  std::string filepath = "unused.xhtml";
  Epub epub;
  GfxRenderer renderer;
  CssParser cssParser{"/tmp"};
  ChapterHtmlSlimParser parser{epub,  filepath, renderer, 0,  1.0f, false, false, 0, 480, 800,     false,
                               false, false,    0,        {}, true, "",    "",    0, {},  nullptr, &cssParser};
  std::array<ChapterHtmlSlimParser::StyleStackEntry, ChapterHtmlSlimParser::MAX_INLINE_STYLE_DEPTH> inlineStyles{};
  std::array<BlockStyle, ChapterHtmlSlimParser::MAX_BLOCK_STYLE_DEPTH> blockStyles{};

  void SetUp() override {
    parser.currentTextBlock = std::make_unique<ParsedText>(false);
    parser.inlineStyleBuf_ = inlineStyles.data();
    parser.blockStyleBuf_ = blockStyles.data();
    parser.blockStyleCount_ = 1;
    parser.containerWidths_[0] = parser.viewportWidth;
  }
};

TEST_P(ChapterHtmlSlimParserTest, KeepsCssVerticalAlignAndInternalLinkMetadata) {
  const char* verticalAlign = GetParam();
  const char* expectedHref = "#note-target";
  const XML_Char* attributes[] = {"href", expectedHref, "style", verticalAlign, nullptr};

  ChapterHtmlSlimParser::startElement(&parser, "a", attributes);
  ChapterHtmlSlimParser::characterData(&parser, "1", 1);
  ChapterHtmlSlimParser::endElement(&parser, "a");

  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  const auto style = parser.currentTextBlock->getWordStyleAt(0);
  const auto expectedStyle =
      std::string(verticalAlign).find("super") != std::string::npos ? EpdFontFamily::SUP : EpdFontFamily::SUB;
  EXPECT_NE(static_cast<uint8_t>(style) & static_cast<uint8_t>(expectedStyle), 0u);

  ASSERT_EQ(parser.pendingFootnotes.size(), 1u);
  const FootnoteEntry& footnote = parser.pendingFootnotes.front().second;
  EXPECT_STREQ(footnote.href, expectedHref);
  ASSERT_NE(footnote.linkId, 0u);
  ASSERT_EQ(parser.currentTextBlock->wordBackgroundBlack.size(), 1u);
  const uint8_t wordLinkId =
      static_cast<uint8_t>((parser.currentTextBlock->wordBackgroundBlack.front() & TextBlock::WORD_FLAG_LINK_ID_MASK) >>
                           TextBlock::WORD_FLAG_LINK_ID_SHIFT);
  EXPECT_EQ(wordLinkId, footnote.linkId);
}

INSTANTIATE_TEST_SUITE_P(CssVerticalAlign, ChapterHtmlSlimParserTest,
                         ::testing::Values("vertical-align: super", "vertical-align: sub"));

TEST_F(ChapterHtmlSlimParserTest, PreservesEmptyInlinePaddingBeforeDialogueText) {
  parser.cssParser->rulesBySelector_[".spacey"] = CssParser::parseInlineStyle("padding-left: 2em");
  ChapterHtmlSlimParser::characterData(&parser, "EERO:", 5);
  const XML_Char* attributes[] = {"class", "spacey", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "span", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, "Kappusiwai!", 11);
  parser.flushPartWordBuffer();

  ASSERT_EQ(parser.currentTextBlock->words.size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "EERO:");
  EXPECT_EQ(parser.currentTextBlock->words[1], "Kappusiwai!");
  ASSERT_EQ(parser.currentTextBlock->inlinePaddings.size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->inlinePaddings[0].wordIndex, 1u);
  EXPECT_EQ(parser.currentTextBlock->inlinePaddings[0].pixels, 24);
  EXPECT_TRUE(parser.currentTextBlock->wordContinues[1]);

  std::shared_ptr<TextBlock> renderedLine;
  ASSERT_TRUE(parser.currentTextBlock->layoutAndExtractLines(
      renderer, 0, 480,
      [&renderedLine](std::shared_ptr<TextBlock> line, uint32_t, uint32_t) { renderedLine = std::move(line); }));
  ASSERT_NE(renderedLine, nullptr);
  ASSERT_EQ(renderedLine->wordCount(), 2u);
  EXPECT_EQ(renderedLine->wordXpos(0), 0);
  EXPECT_EQ(renderedLine->wordXpos(1), 24);
}

TEST_F(ChapterHtmlSlimParserTest, UsesOptimizerImageDimensionsWithoutReadingTheCompressedImage) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 800;
  epub.optimizerImageHeight = 7;
  const XML_Char* attributes[] = {"src", "wide.jpg", nullptr};

  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);

  EXPECT_EQ(epub.streamReadCount, 0u);
  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 1u);
  ASSERT_EQ(parser.currentPage->elements.front()->getTag(), TAG_PageImage);
  const auto& image = static_cast<const PageImage&>(*parser.currentPage->elements.front()).getImageBlock();
  EXPECT_EQ(image.getWidth(), 480);
  EXPECT_EQ(image.getHeight(), 4);
  EXPECT_FALSE(static_cast<const PageImage&>(*parser.currentPage->elements.front()).isInlineImage());
}

TEST_F(ChapterHtmlSlimParserTest, PlacesSmallImageInsideTextLine) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 16;
  epub.optimizerImageHeight = 16;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};

  ChapterHtmlSlimParser::characterData(&parser, "Before", 6);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::characterData(&parser, "After", 5);
  parser.flushPartWordBuffer();
  parser.makePages();

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  EXPECT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  const auto& line = static_cast<const PageLine&>(*parser.currentPage->elements[0]);
  EXPECT_EQ(line.getBlock()->wordCount(), 2u);
  const auto& image = static_cast<const PageImage&>(*parser.currentPage->elements[1]);
  EXPECT_TRUE(image.isInlineImage());
  EXPECT_EQ(image.yPos, parser.currentPage->elements[0]->yPos);
  EXPECT_EQ(image.getImageBlock().getWidth(), 16);
  EXPECT_TRUE(parser.pendingInlineImages.empty());
}

TEST_F(ChapterHtmlSlimParserTest, WrapsTextAfterInlineImageWithoutSplittingTheImage) {
  renderer.textAdvancePerChar = 4;
  parser.viewportWidth = 22;
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 16;
  epub.optimizerImageHeight = 16;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};

  ChapterHtmlSlimParser::characterData(&parser, "A", 1);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  ChapterHtmlSlimParser::characterData(&parser, "B", 1);
  parser.flushPartWordBuffer();
  parser.makePages();

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 3u);
  EXPECT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[2]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->xPos, 4);
  EXPECT_EQ(parser.currentPage->elements[0]->yPos, parser.currentPage->elements[1]->yPos);
  EXPECT_EQ(parser.currentPage->elements[2]->yPos, 16);
}

TEST_F(ChapterHtmlSlimParserTest, AlignsTextWithTallerInlineImage) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 20;
  epub.optimizerImageHeight = 32;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};

  ChapterHtmlSlimParser::characterData(&parser, "A", 1);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  parser.makePages();

  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  EXPECT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[0]->yPos, 16);
  EXPECT_EQ(parser.currentPage->elements[1]->yPos, 0);
  EXPECT_EQ(parser.currentPageNextY, 32);
}

TEST_F(ChapterHtmlSlimParserTest, HonorsExplicitBlockDisplayForSmallImage) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 16;
  epub.optimizerImageHeight = 16;
  const XML_Char* attributes[] = {"src", "icon.jpg", "style", "display: block", nullptr};

  ChapterHtmlSlimParser::characterData(&parser, "A", 1);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);

  ASSERT_NE(parser.currentPage, nullptr);
  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  EXPECT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  EXPECT_GE(parser.currentPage->elements[1]->yPos, 16);
}

TEST_F(ChapterHtmlSlimParserTest, HonorsExplicitInlineDisplayForTallerImage) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 20;
  epub.optimizerImageHeight = 48;
  const XML_Char* attributes[] = {"src", "icon.jpg", "style", "display: inline", nullptr};

  ChapterHtmlSlimParser::characterData(&parser, "A", 1);
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  parser.makePages();

  ASSERT_EQ(parser.currentPage->elements.size(), 2u);
  EXPECT_EQ(parser.currentPage->elements[0]->getTag(), TAG_PageLine);
  EXPECT_EQ(parser.currentPage->elements[1]->getTag(), TAG_PageImage);
  EXPECT_EQ(parser.currentPage->elements[0]->yPos, 32);
  EXPECT_EQ(parser.currentPage->elements[1]->yPos, 0);
  EXPECT_EQ(parser.currentPageNextY, 48);
}

TEST_F(ChapterHtmlSlimParserTest, BoundsPendingImagesInAnIconOnlyParagraph) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 1;
  epub.optimizerImageHeight = 1;
  const XML_Char* attributes[] = {"src", "icon.jpg", nullptr};

  for (int i = 0; i < 40; ++i) {
    ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
    ChapterHtmlSlimParser::endElement(&parser, "img");
    EXPECT_LT(parser.pendingInlineImages.size(), parser.MAX_PENDING_INLINE_IMAGES);
  }
  parser.makePages();

  ASSERT_NE(parser.currentPage, nullptr);
  EXPECT_TRUE(parser.pendingInlineImages.empty());
  EXPECT_EQ(parser.currentPage->elements.size(), 40u);
}

TEST_F(ChapterHtmlSlimParserTest, HiddenElementsSuppressContentAndResumeVisibleText) {
  for (const char* tag : {"p", "h1", "span", "div", "a", "table"}) {
    for (const char* value : {"hidden", "", "false"}) {
      const XML_Char* attributes[] = {"hidden", value, "style", "display: block", nullptr};
      ChapterHtmlSlimParser::startElement(&parser, tag, attributes);
      ChapterHtmlSlimParser::startElement(&parser, "span", nullptr);
      ChapterHtmlSlimParser::characterData(&parser, "HIDDEN ", 7);
      ChapterHtmlSlimParser::endElement(&parser, "span");
      ChapterHtmlSlimParser::endElement(&parser, tag);
      EXPECT_EQ(parser.currentTextBlock->size(), 0u);
      EXPECT_EQ(parser.partWordBufferIndex, 0);
    }
  }
  ChapterHtmlSlimParser::characterData(&parser, "Visible ", 8);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "Visible");
}

TEST_F(ChapterHtmlSlimParserTest, StablePageOffsetsCollapseClusteredWhitespace) {
  parser.trackReferenceCharacters = true;
  parser.currentTextBlock = std::make_unique<ParsedText>(false, false, false, false, false, 0, BlockStyle{}, true);

  constexpr char text[] = "  Alpha     Beta ";
  ChapterHtmlSlimParser::characterData(&parser, text, sizeof(text) - 1);
  parser.flushPartWordBuffer();

  ASSERT_EQ(parser.currentTextBlock->wordReferenceOffsets.size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->wordReferenceOffsets[0], 0u);
  EXPECT_EQ(parser.currentTextBlock->wordReferenceOffsets[1], 6u);
  EXPECT_EQ(parser.referenceTextOffset, 10u);
  EXPECT_TRUE(parser.referenceWhitespacePending);
}

TEST_F(ChapterHtmlSlimParserTest, StablePageOffsetsResumeAfterNestedExcludedMarkup) {
  parser.trackReferenceCharacters = true;
  parser.currentTextBlock = std::make_unique<ParsedText>(false, false, false, false, false, 0, BlockStyle{}, true);

  ChapterHtmlSlimParser::startElement(&parser, "html", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "head", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "style", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "p { display: block; }", 21);
  ChapterHtmlSlimParser::endElement(&parser, "style");
  ChapterHtmlSlimParser::endElement(&parser, "head");
  ChapterHtmlSlimParser::startElement(&parser, "body", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "svg", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "metadata", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "not book text", 13);
  ChapterHtmlSlimParser::endElement(&parser, "metadata");
  ChapterHtmlSlimParser::endElement(&parser, "svg");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  ChapterHtmlSlimParser::characterData(&parser, "Visible text ", 13);
  parser.flushPartWordBuffer();

  EXPECT_EQ(parser.referenceExcludedUntilDepth, INT_MAX);
  EXPECT_EQ(parser.referenceTextOffset, 12u);
  ASSERT_EQ(parser.currentTextBlock->wordReferenceOffsets.size(), 2u);
  EXPECT_EQ(parser.currentTextBlock->wordReferenceOffsets[0], 0u);
  EXPECT_EQ(parser.currentTextBlock->wordReferenceOffsets[1], 8u);
}

TEST_F(ChapterHtmlSlimParserTest, HiddenImageDoesNotReadImageDataWithoutCss) {
  parser.cssParser = nullptr;
  const XML_Char* attributes[] = {"hidden", "", "src", "missing.jpg", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "img", attributes);
  ChapterHtmlSlimParser::endElement(&parser, "img");
  EXPECT_EQ(epub.streamReadCount, 0u);
  EXPECT_EQ(parser.currentPage, nullptr);
}

TEST_F(ChapterHtmlSlimParserTest, HiddenIdsDoNotBecomeAnchorsOrTocPageBreaks) {
  parser.tocAnchors.push_back("hidden-chapter");
  const XML_Char* idFirst[] = {"id", "hidden-chapter", "hidden", "hidden", nullptr};
  const XML_Char* hiddenFirst[] = {"hidden", "", "id", "hidden-chapter", nullptr};
  for (auto* attributes : {idFirst, hiddenFirst}) {
    ChapterHtmlSlimParser::startElement(&parser, "h1", attributes);
    ChapterHtmlSlimParser::characterData(&parser, "Hidden", 6);
    ChapterHtmlSlimParser::endElement(&parser, "h1");
    EXPECT_TRUE(parser.pendingAnchors.empty());
    ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
    EXPECT_TRUE(parser.anchorData.empty());
    EXPECT_EQ(parser.completedPageCount, 0);
    ChapterHtmlSlimParser::endElement(&parser, "p");
  }
}

TEST_F(ChapterHtmlSlimParserTest, NumbersOrderedListsAndRestartsNestedCounters) {
  ChapterHtmlSlimParser::startElement(&parser, "ol", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "1.");

  ChapterHtmlSlimParser::startElement(&parser, "ol", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "1.");
  ChapterHtmlSlimParser::endElement(&parser, "li");
  ChapterHtmlSlimParser::endElement(&parser, "ol");

  ChapterHtmlSlimParser::endElement(&parser, "li");
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "2.");
}

TEST_F(ChapterHtmlSlimParserTest, HonorsOrderedListStartAndItemValue) {
  const XML_Char* listAttributes[] = {"start", "5", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "ol", listAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "5.");
  ChapterHtmlSlimParser::endElement(&parser, "li");

  const XML_Char* itemAttributes[] = {"value", "9", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "li", itemAttributes);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "9.");
  ChapterHtmlSlimParser::endElement(&parser, "li");

  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "10.");
}

TEST_F(ChapterHtmlSlimParserTest, SupportsNegativeOrderedListValues) {
  const XML_Char* listAttributes[] = {"start", "-2", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "ol", listAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "-2.");
  ChapterHtmlSlimParser::endElement(&parser, "li");

  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "-1.");
}

TEST_F(ChapterHtmlSlimParserTest, SupportsMarkerFreeListsAndContainerInsets) {
  const XML_Char* listAttributes[] = {"style", "list-style-type: none; margin-left: 10px; padding-left: 5px", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "ul", listAttributes);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);

  EXPECT_TRUE(parser.currentTextBlock->isEmpty());
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().leftInset(), 15);
}

TEST_F(ChapterHtmlSlimParserTest, HiddenNestedListDoesNotResetOuterCounter) {
  ChapterHtmlSlimParser::startElement(&parser, "ol", nullptr);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  EXPECT_EQ(parser.currentTextBlock->words[0], "1.");
  ChapterHtmlSlimParser::endElement(&parser, "li");

  const XML_Char* hidden[] = {"hidden", "", nullptr};
  ChapterHtmlSlimParser::startElement(&parser, "ul", hidden);
  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ChapterHtmlSlimParser::endElement(&parser, "li");
  ChapterHtmlSlimParser::endElement(&parser, "ul");

  ChapterHtmlSlimParser::startElement(&parser, "li", nullptr);
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "2.");
}

TEST_F(ChapterHtmlSlimParserTest, TextTransformInheritsAndKeepsWordsWhole) {
  const auto element = [&](const char* name, const char* style, const char* text) {
    const XML_Char* attributes[] = {"style", style, nullptr};
    ChapterHtmlSlimParser::startElement(&parser, name, attributes);
    ChapterHtmlSlimParser::characterData(&parser, text, static_cast<int>(strlen(text)));
  };
  element("div", "text-transform: capitalize", "");
  ChapterHtmlSlimParser::startElement(&parser, "p", nullptr);
  const std::string text = "“chapter\u00A0one two ";
  ChapterHtmlSlimParser::characterData(&parser, text.c_str(), static_cast<int>(text.size()));
  element("span", "text-transform: none", "foo");
  ChapterHtmlSlimParser::endElement(&parser, "span");
  ChapterHtmlSlimParser::characterData(&parser, "bar ", 4);
  EXPECT_EQ(parser.currentTextBlock->words, (std::deque<std::string>{"“Chapter", " ", "One", "Two", "foo", "bar"}));
  ChapterHtmlSlimParser::endElement(&parser, "p");
  ChapterHtmlSlimParser::endElement(&parser, "div");

  element("p", "text-transform: uppercase !important", "Dungeon café ελλάδα ґ việt ");
  EXPECT_EQ(parser.currentTextBlock->words, (std::deque<std::string>{"DUNGEON", "CAFÉ", "ΕΛΛΆΔΑ", "Ґ", "VIỆT"}));
  ChapterHtmlSlimParser::endElement(&parser, "p");

  element("p", "text-transform: lowercase", "CAFÉ ΈΝΑ Ґ ЄВРОПА ");
  EXPECT_EQ(parser.currentTextBlock->words, (std::deque<std::string>{"café", "ένα", "ґ", "європа"}));
  ChapterHtmlSlimParser::endElement(&parser, "p");

  element("p", "", "Plain Text ");
  EXPECT_EQ(parser.currentTextBlock->words, (std::deque<std::string>{"Plain", "Text"}));
}

class ChapterPagesTest : public ChapterHtmlSlimParserTest {
 protected:
  std::vector<std::unique_ptr<Page>> pages;

  void SetUp() override {
    ChapterHtmlSlimParserTest::SetUp();
    parser.completePageFn = [this](std::unique_ptr<Page> page, uint16_t, uint16_t, uint32_t, uint32_t) {
      pages.push_back(std::move(page));
    };
  }
  void open(const char* name, const char* attribute = nullptr, const char* value = nullptr) {
    const XML_Char* attributes[] = {attribute, value, nullptr};
    ChapterHtmlSlimParser::startElement(&parser, name, attributes);
  }
  void text(const std::string& value) {
    ChapterHtmlSlimParser::characterData(&parser, value.c_str(), static_cast<int>(value.size()));
  }
  void close(const char* name) { ChapterHtmlSlimParser::endElement(&parser, name); }
  void element(const char* name, const char* content, const char* id = nullptr) {
    open(name, id ? "id" : nullptr, id);
    text(content);
    close(name);
  }
  int pageOf(const std::string& id) {
    for (const auto& [key, page] : parser.getAnchors()) {
      if (key == id) return page;
    }
    return -1;
  }
};

TEST_F(ChapterPagesTest, HeadingMovesToTheNextPageWithItsText) {
  // 50 lines of 16 pixels fit on a page.
  for (int i = 0; i < 49; ++i) element("p", "Line", i == 48 ? "before" : nullptr);
  element("h2", "Title", "title");
  element("p", "Text", "after");
  ASSERT_TRUE(parser.finishParse());

  ASSERT_EQ(pages.size(), 2u);
  EXPECT_EQ(pages[0]->elements.size(), 49u);
  ASSERT_EQ(pages[1]->elements.size(), 2u);
  EXPECT_EQ(pages[1]->elements[0]->yPos, 0);
  EXPECT_EQ(pages[1]->elements[1]->yPos, 16);
  EXPECT_EQ(pageOf("before"), 0);
  EXPECT_EQ(pageOf("title"), 1);
  EXPECT_EQ(pageOf("after"), 1);
}

TEST_F(ChapterPagesTest, HeadingAloneOnAPageStaysThere) {
  parser.viewportHeight = 24;
  element("h2", "Title");
  element("p", "Text");
  ASSERT_TRUE(parser.finishParse());
  EXPECT_EQ(pages.size(), 2u);
}

TEST_F(ChapterPagesTest, AnchorsPointToThePageWhereTheirTextStarts) {
  for (int i = 0; i < 50; ++i) element("p", "Line", i == 0 ? "first" : nullptr);
  element("p", "Note", "note");
  open("p");
  open("a", "name", "old-style");
  close("a");
  text("Next");
  close("p");
  open("p", "id", "empty-at-the-end");
  close("p");
  ASSERT_TRUE(parser.finishParse());
  EXPECT_EQ(pageOf("first"), 0);
  EXPECT_EQ(pageOf("note"), 1);
  EXPECT_EQ(pageOf("old-style"), 1);
  EXPECT_EQ(pageOf("empty-at-the-end"), 1);
}

TEST_F(ChapterPagesTest, ChapterFromTheContentsListStartsOnAFreshPage) {
  parser.tocAnchors = {"c1", "c2"};
  element("h1", "One", "c1");
  element("p", "Text");
  open("p");
  open("a", "id", "c2");
  close("a");
  text("Two");
  close("p");
  ASSERT_TRUE(parser.finishParse());
  ASSERT_EQ(pages.size(), 2u);
  EXPECT_EQ(pageOf("c1"), 0);
  EXPECT_EQ(pageOf("c2"), 1);
}

TEST_F(ChapterPagesTest, BlocksPassTheirTextStyleOn) {
  open("blockquote", "style", "font-style: italic");
  open("p");
  text("quoted ");
  EXPECT_NE(parser.currentTextBlock->getWordStyleAt(0) & EpdFontFamily::ITALIC, 0);
  close("p");
  open("p", "style", "font-style: normal");
  text("plain ");
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(0) & EpdFontFamily::ITALIC, 0);
  close("p");
  close("blockquote");
  open("p");
  text("after ");
  EXPECT_EQ(parser.currentTextBlock->getWordStyleAt(0) & EpdFontFamily::ITALIC, 0);
  EXPECT_EQ(parser.inlineStyleCount_, 0u);
}

TEST_F(ChapterPagesTest, ClosingBlocksInsideATableKeepsTheStyleAround) {
  open("div", "style", "margin-left: 10px");
  open("table");
  open("tr");
  open("td");
  element("p", "a");
  element("p", "b");
  open("table");
  open("tr");
  element("td", "inner");
  element("td", "cell");
  close("tr");
  close("table");
  EXPECT_EQ(parser.currentTextBlock->words, (std::deque<std::string>{"a", "b", "inner", "cell"}));
  close("td");
  close("tr");
  close("table");
  open("p");
  EXPECT_EQ(parser.currentTextBlock->getBlockStyle().leftInset(), 10);
  close("p");
  close("div");
  EXPECT_EQ(parser.blockStyleCount_, 1u);
  EXPECT_EQ(parser.depth, 0);
}

TEST_F(ChapterPagesTest, VeryDeepNestingKeepsTheStacksBalanced) {
  for (int i = 0; i < 300; ++i) open("div", "style", "font-weight: bold; padding-top: 30000px");
  text("deep");
  for (int i = 0; i < 300; ++i) close("div");
  EXPECT_EQ(parser.blockStyleCount_, 1u);
  EXPECT_EQ(parser.inlineStyleCount_, 0u);
  ASSERT_TRUE(parser.finishParse());
  ASSERT_EQ(pages.size(), 1u);
  EXPECT_EQ(pages[0]->elements[0]->yPos, 0);
}

TEST_F(ChapterPagesTest, PrintedPageMarksOnBookTextKeepTheText) {
  open("span", "epub:type", "pagebreak");
  text("12 ");
  close("span");
  EXPECT_TRUE(parser.currentTextBlock->isEmpty());
  open("p", "epub:type", "pagebreak");
  text("Text ");
  EXPECT_EQ(parser.currentTextBlock->size(), 1u);
}

TEST_F(ChapterPagesTest, TextAfterAClosedHeadingIsItsOwnParagraph) {
  parser.hyphenationEnabled = true;
  open("h1");
  text("Title");
  EXPECT_FALSE(parser.currentTextBlock->hyphenationEnabled);
  close("h1");
  text("\n");
  EXPECT_EQ(parser.currentTextBlock->words[0], "Title");
  text("text ");
  ASSERT_EQ(parser.currentTextBlock->size(), 1u);
  EXPECT_EQ(parser.currentTextBlock->words[0], "text");
  EXPECT_TRUE(parser.currentTextBlock->hyphenationEnabled);
}

TEST_F(ChapterPagesTest, PreformattedTextKeepsItsLines) {
  element("pre", "\none\ntwo\n\nthree");
  ASSERT_TRUE(parser.finishParse());
  ASSERT_EQ(pages.size(), 1u);
  ASSERT_EQ(pages[0]->elements.size(), 3u);
  EXPECT_EQ(pages[0]->elements[0]->yPos, 0);
  EXPECT_EQ(pages[0]->elements[1]->yPos, 16);
  EXPECT_EQ(pages[0]->elements[2]->yPos, 48);
}

TEST_F(ChapterPagesTest, InvisibleMarksInTextKeepThePositionCount) {
  text("a\xEF\xBB\xBF" "b\xC2\xA0" "c d ");
  EXPECT_EQ(parser.currentTextBlock->words, (std::deque<std::string>{"ab", " ", "c", "d"}));
  EXPECT_EQ(parser.currentTextBlock->visibleOffsetAt(2), 4u);
  EXPECT_EQ(parser.currentTextBlock->visibleOffsetAt(3), 6u);
}

}  // namespace

TEST_F(ChapterPagesTest, HangingIndentStaysInsideTheTextWhenTheMarginIsCapped) {
  // The reader caps margins at 2em, here 24 pixels. Line starts of the first two lines.
  renderer.textAdvancePerChar = 8;
  const auto lineStarts = [&](const char* outer, const char* own) {
    parser.currentPage.reset();
    open("div", "style", outer);
    open("p", "style", own);
    for (int i = 0; i < 120; ++i) text("words ");
    close("p");
    close("div");
    parser.makePages();
    std::vector<int> starts;
    for (const auto& element : parser.currentPage->elements) {
      if (element->getTag() != TAG_PageLine) continue;
      starts.push_back(element->xPos + static_cast<const PageLine&>(*element).getBlock()->wordXpos(0));
    }
    starts.resize(2, -999);
    return std::make_pair(starts[0], starts[1]);
  };
  EXPECT_EQ(lineStarts("margin-left: 4em", "text-indent: -4em"), std::make_pair(0, 24));
  EXPECT_EQ(lineStarts("margin-left: 0", "margin-left: 5em; text-indent: -3em"), std::make_pair(0, 24));
  EXPECT_EQ(lineStarts("margin-left: 4em", "text-indent: -5em"), std::make_pair(-12, 24));
  EXPECT_EQ(lineStarts("margin-left: 2em", "text-indent: -1em"), std::make_pair(12, 24));
}

TEST_F(ChapterPagesTest, PictureWidthFollowsTheBlockAroundIt) {
  epub.optimizerImageAvailable = true;
  epub.optimizerImageWidth = 800;
  epub.optimizerImageHeight = 400;
  open("div", "style", "width: 50%");
  open("p");
  open("img", "src", "ornament.jpg");
  close("img");
  close("p");
  close("div");
  open("img", "src", "wide.jpg");
  close("img");

  std::vector<int> widths;
  for (const auto& element : parser.currentPage->elements) {
    if (element->getTag() == TAG_PageImage) {
      widths.push_back(static_cast<const PageImage&>(*element).getImageBlock().getWidth());
    }
  }
  EXPECT_EQ(widths, (std::vector<int>{240, 480}));
}
