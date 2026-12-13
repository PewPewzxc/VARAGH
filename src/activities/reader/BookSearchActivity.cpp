#include "BookSearchActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include "MappedInputManager.h"
#include "activities/util/OptionSelectionActivity.h"
#include "components/UITheme.h"
#include "util/DictionaryActivityUtils.h"

namespace {
#ifdef BOARD_HAS_PSRAM
constexpr size_t MAX_MATCHES = 100;
#else
constexpr size_t MAX_MATCHES = 40;
#endif
constexpr unsigned long NOTHING_FOUND_MS = 1500;
}  // namespace

void BookSearchActivity::onEnter() {
  Activity::onEnter();
  RenderLock lock(*this);
  GUI.drawPopup(renderer, tr(STR_SEARCH_PROGRESS));
}

void BookSearchActivity::loop() {
  if (finished_) return;  // the list is opening or closing
  int x = 0;
  int y = 0;
  if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
      (mappedInput.hasTouch() && mappedInput.wasScreenTapped(x, y))) {
    DictUtils::cancelAndFinish(*this);
    return;
  }
  if (nextSpine_ < epub_->getSpineItemsCount() && matches_.size() < MAX_MATCHES) {
    searchNextChapter();
    return;
  }
  finished_ = true;
  LOG_INF("FIND", "%u matches in %d chapters", static_cast<unsigned>(matches_.size()), nextSpine_);
  if (!matches_.empty()) {
    showMatches();
    return;
  }
  {
    RenderLock lock(*this);
    renderer.clearScreen();
    GUI.drawPopup(renderer, tr(STR_NOT_FOUND));
  }
  delay(NOTHING_FOUND_MS);
  DictUtils::cancelAndFinish(*this);
}

void BookSearchActivity::searchNextChapter() {
  RenderLock lock(*this);
  // Unpacking may use the framebuffer's memory; whatever comes next draws the whole screen.
  GfxRenderer::FrameBufferLoan loan(renderer);
  ChapterTextSearch search(query_, nextSpine_, matches_, MAX_MATCHES);
  epub_->readItemContentsToStream(epub_->getSpineItem(nextSpine_).href, search, 2048, /*allowEarlyStop=*/true);
  search.finish();
  ++nextSpine_;
}

void BookSearchActivity::showMatches() {
  std::vector<std::string> snippets;
  std::vector<std::string> chapters;
  snippets.reserve(matches_.size());
  chapters.reserve(matches_.size());
  int spine = -1;
  std::string chapter;
  {
    RenderLock lock(*this);
    for (auto& match : matches_) {
      if (match.spineIndex != spine) {
        spine = match.spineIndex;
        const int toc = epub_->getTocIndexForSpineIndex(spine);
        chapter = toc >= 0 ? epub_->getTocItem(toc).title : std::string(tr(STR_UNKNOWN_CHAPTER));
      }
      snippets.push_back(std::move(match.snippet));
      chapters.push_back(chapter);
    }
  }
  auto list = makeUniqueNoThrow<OptionSelectionActivity>(renderer, mappedInput, "BookSearchResults",
                                                         StrId::STR_FIND_IN_BOOK, std::move(snippets), 0,
                                                         /*readerMode=*/true, /*showTouchHeaderBackButton=*/true);
  if (!list) {
    LOG_ERR("FIND", "OOM: result list");
    DictUtils::cancelAndFinish(*this);
    return;
  }
  list->setSubtitles(std::move(chapters));
  startActivityForResult(std::move(list), [this](const ActivityResult& result) {
    const auto* chosen = result.isCancelled ? nullptr : std::get_if<OptionSelectionResult>(&result.data);
    if (!chosen || chosen->index >= matches_.size()) {
      DictUtils::cancelAndFinish(*this);
      return;
    }
    const auto& match = matches_[chosen->index];
    setResult(TextPositionResult{match.spineIndex, match.offset});
    finish();
  });
}
