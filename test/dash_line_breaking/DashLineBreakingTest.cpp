#include <Epub/ParsedText.h>
#include <Epub/blocks/TextBlock.h>
#include <Epub/hyphenation/Hyphenator.h>
#include <GfxRenderer.h>
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

namespace {

using Lines = std::vector<std::vector<std::string>>;

// Fixture metrics (stub renderer): every glyph is 8 px wide and a space is 4 px.
// Words come back in visual order, left to right.
Lines layout(const std::vector<const char*>& words, const uint16_t width, const bool rtl = false) {
  Hyphenator::setPreferredLanguage("en");
  GfxRenderer renderer;
  BlockStyle style;
  style.alignment = CssTextAlign::Justify;
  style.textIndentDefined = true;
  style.directionDefined = rtl;
  style.isRtl = rtl;
  ParsedText text(false, false, false, false, false, 0, style);
  for (const char* word : words) text.addWord(word, EpdFontFamily::REGULAR);
  Lines lines;
  EXPECT_TRUE(text.layoutAndExtractLines(renderer, 0, width, [&](std::shared_ptr<TextBlock> block, uint32_t, uint32_t) {
    auto& line = lines.emplace_back();
    for (uint16_t i = 0; i < block->wordCount(); ++i) line.emplace_back(block->wordText(i));
  }));
  return lines;
}

}  // namespace

TEST(DashLineBreaking, BreaksAfterDashBetweenWords) {
  EXPECT_EQ(layout({"hola", "foo—barbar"}, 70), (Lines{{"hola", "foo—"}, {"barbar"}}));
  EXPECT_EQ(layout({"well-known"}, 48), (Lines{{"well-"}, {"known"}}));
}

TEST(DashLineBreaking, ClosingPunctuationStaysWithTheDash) {
  // "hola foo—" fits in 70 px but the closing mark does not, so the whole word moves down.
  for (const char* token : {"foo—.", "foo—,", "foo—!", "foo—?", "foo—»", "foo—”", "foo—)", "foo—؟", "foo—،"}) {
    EXPECT_EQ(layout({"hola", token}, 70), (Lines{{"hola"}, {token}})) << token;
  }
}

TEST(DashLineBreaking, NumbersJoinedByHyphensStayWhole) {
  EXPECT_EQ(layout({"on", "2026-10-05."}, 100), (Lines{{"on"}, {"2026-10-05."}}));
}

TEST(PersianLine, DateKeepsItsOrder) {
  EXPECT_EQ(layout({"ساخته", "در", "2026-10-05."}, 400, true), (Lines{{"2026-10-05.", "در", "ساخته"}}));
  EXPECT_EQ(layout({"ساخته", "در", "۱۴۰۵-۰۷-۱۳."}, 400, true), (Lines{{"۱۴۰۵-۰۷-۱۳.", "در", "ساخته"}}));
}

// The paragraph of notes/lion-1.3.1-problems (a "(" that lands at the start of a line), at many widths,
// with the book's direction given and not given: every line is all Persian, so it is the source reversed.
TEST(PersianLine, OpeningBracketAtLineStartStaysRightToLeft) {
  const std::vector<const char*> words = {"هیچ", "عقل",  "و",   "خردی", "به",    "اندازه‌ی", "او",  "نمی‌رسد",
                                          "(",   "اینجا", "اشاره", "به",  "نکته‌ای", "فلسفی",  "و",   "عرفانی",
                                          "دارد", "که",   "در",  "فلسفه", "شده‌است)"};
  for (const bool directionGiven : {true, false}) {
    for (uint16_t width = 80; width <= 400; width += 4) {
      size_t next = 0;
      for (const auto& line : layout(words, width, directionGiven)) {
        for (size_t i = line.size(); i-- > 0;) {
          ASSERT_EQ(line[i], words[next++]) << "width " << width << " given " << directionGiven;
        }
      }
      ASSERT_EQ(next, words.size());
    }
  }
}

// » opens a quotation in German: the space before it stretches like the others.
TEST(JustifiedLine, SpaceBeforeOpeningGermanQuoteStretches) {
  GfxRenderer renderer;
  BlockStyle style;
  style.alignment = CssTextAlign::Justify;
  ParsedText text(false, false, false, false, false, 0, style);
  for (const char* word : {"aa", "»bb", "cc", "dddddddddd"}) text.addWord(word, EpdFontFamily::REGULAR);
  std::shared_ptr<TextBlock> first;
  ASSERT_TRUE(text.layoutAndExtractLines(renderer, 0, 100, [&](std::shared_ptr<TextBlock> block, uint32_t, uint32_t) {
    if (!first) first = std::move(block);
  }));
  ASSERT_EQ(first->wordCount(), 3u);
  const int gapBeforeQuote = first->wordXpos(1) - first->wordXpos(0) - 2 * 8;
  const int gapAfterQuote = first->wordXpos(2) - first->wordXpos(1) - 3 * 8;
  EXPECT_GT(gapBeforeQuote, 4);
  EXPECT_NEAR(gapBeforeQuote, gapAfterQuote, 1);
}
