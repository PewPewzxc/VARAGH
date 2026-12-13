#include "FootnotePopupActivity.h"

#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <optional>

#include "MappedInputManager.h"
#include "components/TouchActionButtons.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/DictionaryActivityUtils.h"
#include "util/WordForms.h"

void FootnotePopupActivity::onEnter() {
  Activity::onEnter();
  requestUpdate();
}

void FootnotePopupActivity::close(const bool fullPage) {
  if (!fullPage) {
    DictUtils::cancelAndFinish(*this);
    return;
  }
  setResult(ActivityResult{});
  finish();
}

void FootnotePopupActivity::loop() {
  int x = 0;
  int y = 0;
  if (mappedInput.hasTouch() && mappedInput.wasScreenTapped(x, y)) {
    const Rect& b = fullPageButton_;
    close(x >= b.x && x < b.x + b.width && y >= b.y && y < b.y + b.height);
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    close(true);
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
      DictUtils::dictionaryPageButtonTriggered(mappedInput, true) ||
      DictUtils::dictionaryPageButtonTriggered(mappedInput, false)) {
    close(false);
  }
}

void FootnotePopupActivity::wrapText(const int width, const int maxLines) {
  if (!lines_.empty()) return;
  renderer.ensureSdCardFontReady(fontId_, text_.c_str());
  size_t start = 0;
  while (start < text_.size()) {
    if (static_cast<int>(lines_.size()) >= maxLines) {
      lines_.back() = renderer.truncatedText(fontId_, (lines_.back() + " \xE2\x80\xA6").c_str(), width);
      return;
    }
    const size_t end = std::min(text_.find('\n', start), text_.size());
    for (auto& line : renderer.wrappedText(fontId_, text_.substr(start, end - start).c_str(), width,
                                           maxLines - static_cast<int>(lines_.size()))) {
      lines_.push_back(std::move(line));
    }
    start = end + 1;
  }
}

void FootnotePopupActivity::render(RenderLock&&) {
  drawPage_();

  const auto& metrics = UITheme::getInstance().getMetrics();
  const bool touch = mappedInput.hasTouch();
  const int pad = metrics.optionPopupInnerPadding;
  const int frame = metrics.popupFrameThickness;
  const int lineHeight = renderer.getLineHeight(fontId_);
  const int hints = metrics.buttonHintsHeight + metrics.verticalSpacing;
  const int buttonArea = touch ? TouchActionButtons::kDefaultHeight + pad : 0;
  const int width = renderer.getScreenWidth() - (metrics.optionPopupDialogSideMargin + hints * !touch) * 2;
  const int maxLines = std::max(1, (renderer.getScreenHeight() * 3 / 5 - pad * 2 - buttonArea) / lineHeight);
  wrapText(width - pad * 2, maxLines);

  const int height = pad * 2 + static_cast<int>(lines_.size()) * lineHeight + buttonArea;
  const int x = (renderer.getScreenWidth() - width) / 2;
  const int y = renderer.getScreenHeight() - hints - metrics.optionPopupDialogSideMargin - height;

  const auto drawLines = [&] {
    int lineY = y + pad;
    for (const auto& line : lines_) {
      const int lineX = WordForms::isArabicScript(line)
                            ? x + width - pad - renderer.getTextAdvanceX(fontId_, line.c_str(), EpdFontFamily::REGULAR)
                            : x + pad;
      renderer.drawText(fontId_, lineX, lineY, line.c_str());
      lineY += lineHeight;
    }
  };
  // An SD font draws only letters prepared beforehand; drawing while it scans just collects them.
  std::optional<FontCacheManager::PrewarmScope> letters;
  auto* fonts = renderer.getFontCacheManager();
  if (fonts && (renderer.isSdCardFont(fontId_) || renderer.hasScriptFallback(fontId_))) {
    letters.emplace(*fonts, FontCacheManager::PreparationPolicy::Normal);
    drawLines();
    letters->endScanAndPrewarm();
  }

  renderer.fillRect(x - frame * 2, y - frame * 2, width + frame * 4, height + frame * 4, false);
  renderer.fillRect(x - frame, y - frame, width + frame * 2, height + frame * 2, true);
  renderer.fillRect(x, y, width, height, false);
  drawLines();

  if (touch) {
    const Rect row{x + pad, y + height - pad - TouchActionButtons::kDefaultHeight, width - pad * 2,
                   TouchActionButtons::kDefaultHeight};
    TouchActionButtons::Layout buttons;
    buttons.container = row;
    buttons.count = 2;
    const int half = (row.width - pad) / 2;
    buttons.buttons[0] = Rect{row.x, row.y, half, row.height};
    buttons.buttons[1] = Rect{row.x + row.width - half, row.y, half, row.height};
    fullPageButton_ = buttons.buttons[0];
    const char* labels[] = {tr(STR_OPEN_FULL_PAGE), tr(STR_CLOSE)};
    TouchActionButtons::draw(renderer, buttons, labels);
  } else {
    // The labels take the place of the status bar.
    renderer.fillRect(0, renderer.getScreenHeight() - hints, renderer.getScreenWidth(), hints, false);
    const auto labels = mappedInput.mapLabels(tr(STR_CLOSE), tr(STR_OPEN_FULL_PAGE), "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
}
