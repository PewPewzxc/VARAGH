#include "DictionaryLookupController.h"

#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <I18n.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <cstdio>

#include "network/OnlineDictionary.h"
#include "../activities/Activity.h"
#include "../activities/network/OnlineDictionaryActivity.h"
#include "../activities/reader/DictionarySuggestionsActivity.h"
#include "../activities/settings/DictionarySelectActivity.h"
#include "CrossPointSettings.h"
#include "DictionaryLookupWorker.h"
#include "MappedInputManager.h"
#include "Memory.h"
#include "MemoryBudget.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "components/UIThemeTokens.h"
#include "components/UiAppHelpers.h"
#include "fontIds.h"
#include "util/Dictionary.h"
#include "util/DictionaryRegistry.h"

DictionaryLookupController::DictionaryLookupController(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                       Activity& owner, const std::string& cachePath,
                                                       const bool allowCreateClipping)
    : renderer(renderer),
      mappedInput(mappedInput),
      owner(owner),
      cachePath(cachePath),
      allowCreateClipping_(allowCreateClipping)
#if CROSSINK_APP_CAP_TOUCH
      ,
      notFoundUiTarget(makeUiTarget(renderer)),
      notFoundUiApp(notFoundUiTarget, notFoundUiTarget.deviceContext())
#endif
{
}

DictionaryLookupController::~DictionaryLookupController() { onExit(); }

namespace {
constexpr int kDictionarySwitchTouchHeight = 56;
constexpr size_t kDictionaryNotFoundTitleCapacity = 96;

void dictionaryNotFoundTitle(char (&title)[kDictionaryNotFoundTitleCapacity]) {
  snprintf(title, sizeof(title), "%s: %s", tr(STR_DICTIONARY), tr(STR_NOT_FOUND));
}

Rect dictionarySwitchTouchRect(const GfxRenderer& renderer) {
  const int buttonHintsHeight = UITheme::getInstance().getMetrics().buttonHintsHeight;
  return Rect{0, renderer.getScreenHeight() - buttonHintsHeight - kDictionarySwitchTouchHeight,
              renderer.getScreenWidth(), kDictionarySwitchTouchHeight};
}

void logDictionaryLookupTaskEnd() {
  MemoryBudget::logHeapShape("dict.lookup_done");
#if defined(ENABLE_SERIAL_LOG) && LOG_LEVEL >= 2
  LOG_DBG("HEAP", "stage=dict.lookup_stack highWater=%u", static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
#endif
}

}  // namespace

void DictionaryLookupController::startLookup(const std::string& word, bool recordHistory) {
  MemoryBudget::logHeapShape("dict.lookup_start");
  lookupWord = word;
  // Set before the worker starts; it reads this on its own task.
  phraseFallbackWord_ = std::move(pendingPhraseFallback_);
  pendingPhraseFallback_.clear();
  foundWord.clear();
  foundLocation = DictLocation{};
  lookupDone = false;
  lookupCancelled = false;
  lookupCancelRequested = false;
  lookupReadError = false;
  lookupMatchedStem = false;
  recordHistory_ = recordHistory;
  // Listed here because the card scan does not fit the lookup task's small stack.
  if (SETTINGS.lookInOtherDictionaries && otherDictionaries_.empty()) {
    DictionaryRegistry installed;
    installed.discover();
    for (const auto& entry : installed.getEntries()) otherDictionaries_.push_back(entry.basePath);
  }
  state = LookupState::LookingUp;
  lookupStartedMs_ = millis();
  popupPending_ = lookupToastEnabled_;
  if (!lookupToastEnabled_) owner.requestUpdate();
  if (!DictionaryLookupWorker::instance().start(*this)) {
    showMemoryErrorAndReset();
  }
}

void DictionaryLookupController::startLookupAsSuggestion(const std::string& word) {
  nextIsSuggestion = true;
  startLookup(word);
}

void DictionaryLookupController::setNotFound() {
  state = LookupState::NotFound;
#if CROSSINK_APP_CAP_TOUCH
  if (mappedInput.hasTouch()) {
    notFoundUiReady = false;
    applySharedUiTheme(notFoundUiApp, notFoundUiTarget);
    if (allowCreateClipping_) {
      notFoundUiApp.setScreen(&DictionaryLookupController::notFoundScreen, this);
    }
  }
#endif
  owner.requestUpdate();
}

void DictionaryLookupController::onExit() {
  lookupCancelRequested = true;
  DictionaryLookupWorker::instance().waitForOwner(*this);
}

void DictionaryLookupController::requestBack() {
  if (state == LookupState::LookingUp) {
    lookupCancelRequested = true;
  } else if (state != LookupState::Idle) {
    state = LookupState::Idle;
    nextIsSuggestion = false;
  }
  owner.requestUpdate();
}

DictionaryLookupController::LookupEvent DictionaryLookupController::handleInput() {
  if (state == LookupState::LookingUp) {
    if (lookupDone) {
      state = LookupState::Idle;
      if (lookupCancelRequested || lookupCancelled) {
        nextIsSuggestion = false;
        return LookupEvent::Cancelled;
      }

      if (foundLocation.found) {
        foundWord = std::move(foundLocation.headword);
        foundStatus = nextIsSuggestion           ? FoundStatus::Suggestion
                      : foundLocation.matchedAltForm ? FoundStatus::AltForm
                      : lookupMatchedStem            ? FoundStatus::Stem
                                                     : FoundStatus::Direct;
        nextIsSuggestion = false;
        return LookupEvent::FoundDefinition;
      }

      if (lookupReadError) {
        showReadError();
        return LookupEvent::None;
      }

      if (onlineFallback_ && !nextIsSuggestion && OnlineDictionary::readyInPlace(cachePath)) {
        return LookupEvent::TryOnline;
      }
      handleLookupFailed();
      return LookupEvent::None;
    }

    // Most lookups are done before a popup could be on the screen; only a slow one says so.
    if (popupPending_ && millis() - lookupStartedMs_ > LOOKUP_POPUP_DELAY_MS) {
      popupPending_ = false;
      // The render task may still be refreshing the page: two tasks must not draw at once.
      RenderLock lock;
      GUI.drawPopup(renderer, tr(STR_DICT_LOOKING_UP));  // refreshes the screen itself
    }
    // Task still running — check for cancel
    if (!lookupCancelRequested && mappedInput.wasReleased(MappedInputManager::Button::Back)) {
      lookupCancelRequested = true;
      owner.requestUpdate();
    }
    return LookupEvent::None;
  }

  if (state == LookupState::NotFound || state == LookupState::ReadError) {
#if CROSSINK_APP_CAP_TOUCH
    freeink::ui::ActionId touchAction = freeink::ui::NO_ACTION;
    const bool headerTapped = state == LookupState::NotFound && TouchHeaderBackButton::wasTapped(mappedInput, renderer);
    if (state == LookupState::NotFound && notFoundUiReady && mappedInput.hasTouch()) {
      const auto event = notFoundUiApp.route(touchSnapshotFrom(mappedInput));
      if (notFoundUiApp.invalidated()) owner.requestUpdate();
      touchAction = event.action;
    }
    if (state == LookupState::NotFound && allowCreateClipping_ && touchAction == ACTION_CREATE_CLIPPING) {
      state = LookupState::Idle;
      return LookupEvent::CreateClipping;
    }
    if (state == LookupState::NotFound && allowCreateClipping_ && touchAction == ACTION_ADD_TO) {
      state = LookupState::Idle;
      return LookupEvent::AddTo;
    }
    if (state == LookupState::NotFound && touchAction == ACTION_SWITCH_DICTIONARY) {
      state = LookupState::Idle;
      return LookupEvent::SwitchDictionary;
    }
    if (state == LookupState::ReadError) {
      int touchX = 0;
      int touchY = 0;
      const Rect switchRect = dictionarySwitchTouchRect(renderer);
      if (mappedInput.hasTouch() && mappedInput.wasScreenTapped(touchX, touchY) && touchX >= switchRect.x &&
          touchX < switchRect.x + switchRect.width && touchY >= switchRect.y &&
          touchY < switchRect.y + switchRect.height) {
        state = LookupState::Idle;
        return LookupEvent::SwitchDictionary;
      }
    }
#endif
    if (mappedInput.wasReleased(MappedInputManager::Button::Left)) {
      state = LookupState::Idle;
      return LookupEvent::SwitchDictionary;
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      state = LookupState::Idle;
      return LookupEvent::NotFoundDismissedDone;
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Back)
#if CROSSINK_APP_CAP_TOUCH
        || headerTapped
#endif
    ) {
      state = LookupState::Idle;
      return LookupEvent::NotFoundDismissedBack;
    }
    return LookupEvent::None;
  }

  return LookupEvent::None;
}

#if CROSSINK_APP_CAP_TOUCH
void DictionaryLookupController::notFoundScreen(NotFoundUiApp::ScreenType& screen, void* user) {
  static_cast<DictionaryLookupController*>(user)->buildNotFoundScreen(screen);
}

void DictionaryLookupController::buildNotFoundScreen(NotFoundUiApp::ScreenType& screen) {
  if (!mappedInput.hasTouch()) return;

  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto& theme = screen.theme();
  const uint8_t actionCount = allowCreateClipping_ ? 2 : 0;
  const int16_t actionHeight = std::max<int16_t>(theme.rowHeight, kDictionarySwitchTouchHeight);
  const int16_t actionGap = theme.spaceMd;
  const int16_t actionBandHeight =
      actionCount == 0
          ? 0
          : static_cast<int16_t>(actionHeight * actionCount + actionGap * static_cast<int16_t>(actionCount - 1));
  // Keep the final action clear of the e-ink panel's bottom edge. The visible
  // button-hint strip is not enough margin on every touch device.
  screen.setContentMargin(
      freeink::ui::Insets{0, 0, static_cast<int16_t>(metrics.buttonHintsHeight + theme.spaceLg), 0});
  const freeink::ui::Rect band = screen.takeBottom(actionBandHeight, theme.spaceLg);
  const int16_t inset = static_cast<int16_t>(metrics.contentSidePadding);
  const freeink::ui::Rect area{static_cast<int16_t>(band.x + inset), band.y,
                               std::max<int16_t>(1, static_cast<int16_t>(band.width - inset * 2)), band.height};

  freeink::ui::ButtonProps button;
  button.inputMask = freeink::ui::InputTouch;
  button.styles = freeink::ui::outlinedButtonStyles();
  button.text = theme.bodyText;
  button.text.align = freeink::ui::TextAlign::Center;
  button.minTouchSize = actionHeight;
  auto addButton = [&](const char* label, const freeink::ui::ActionId action, const bool bold, const int index) {
    button.label = label;
    button.action = action;
    button.text.bold = bold;
    screen.button(button, freeink::ui::Rect{area.x, static_cast<int16_t>(area.y + index * (actionHeight + actionGap)),
                                            area.width, actionHeight});
  };
  if (allowCreateClipping_) {
    addButton(tr(STR_SWITCH_DICTIONARY), ACTION_SWITCH_DICTIONARY, false, 0);
    // Second row: [Highlight | Add to...], so the popup keeps its height.
    const int16_t rowY = static_cast<int16_t>(area.y + actionHeight + actionGap);
    const int16_t half = static_cast<int16_t>((area.width - actionGap) / 2);
    button.text.bold = false;
    button.label = tr(STR_SAVE_CLIPPING);
    button.action = ACTION_CREATE_CLIPPING;
    screen.button(button, freeink::ui::Rect{area.x, rowY, half, actionHeight});
    button.label = tr(STR_ADD_TO);
    button.action = ACTION_ADD_TO;
    screen.button(button, freeink::ui::Rect{static_cast<int16_t>(area.x + half + actionGap), rowY,
                                            static_cast<int16_t>(area.width - half - actionGap), actionHeight});
  }
}
#endif

bool DictionaryLookupController::render() {
  const auto& metrics = UITheme::getInstance().getMetrics();

  if (state == LookupState::LookingUp) {
    // A slow lookup draws its popup in handleInput(); nothing to do from the render task.
    // Returning false lets the activity's normal render run (e.g. on cancel, the page repaints
    // which naturally wipes the toast overlay).
    return false;
  }

  if (state == LookupState::NotFound) {
    renderer.clearScreen();
    const int pageWidth = renderer.getScreenWidth();
    const Rect header{0, metrics.topPadding, pageWidth, TouchHeaderBackButton::height(metrics, mappedInput)};
    char title[kDictionaryNotFoundTitleCapacity];
    dictionaryNotFoundTitle(title);
#if CROSSINK_APP_CAP_TOUCH
    if (mappedInput.hasTouchHardware()) {
      TouchHeaderBackButton::draw(renderer, notFoundUiTarget, header, title, true);
      const int y = metrics.topPadding + TouchHeaderBackButton::height(metrics, mappedInput) + metrics.verticalSpacing;
      const auto& theme = notFoundUiApp.theme();
      const int actionHeight = std::max<int>(theme.rowHeight, kDictionarySwitchTouchHeight);
      const int actionBandHeight = allowCreateClipping_ ? actionHeight * 2 + theme.spaceMd : 0;
      const int bottom = renderer.getScreenHeight() - metrics.buttonHintsHeight - theme.spaceLg - actionBandHeight -
                         (allowCreateClipping_ ? theme.spaceLg : 0);
      freeink::ui::TextStyle phraseStyle = notFoundUiApp.theme().bodyText;
      phraseStyle.align = freeink::ui::TextAlign::Center;
      phraseStyle.maxLines = static_cast<uint8_t>(std::max(1, (bottom - y) / renderer.getLineHeight(UI_10_FONT_ID)));
      notFoundUiTarget.text(
          freeink::ui::Rect{static_cast<int16_t>(metrics.contentSidePadding), static_cast<int16_t>(y),
                            static_cast<int16_t>(std::max(1, pageWidth - metrics.contentSidePadding * 2)),
                            static_cast<int16_t>(std::max(1, bottom - y))},
          lookupWord.c_str(), phraseStyle);
      if (allowCreateClipping_) {
        notFoundUiReady = false;
        notFoundUiApp.render();
        notFoundUiReady = true;
      }
      const auto labels =
          mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), tr(STR_DONE), tr(STR_DICT_SWITCH), "");
      GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
      renderer.displayBuffer(HalDisplay::FAST_REFRESH);
      return true;
    }
#endif
    GUI.drawHeader(renderer, header, title);
    const int y = metrics.topPadding + TouchHeaderBackButton::height(metrics, mappedInput) + metrics.verticalSpacing +
                  renderer.getLineHeight(UI_10_FONT_ID);
    const int bottom = renderer.getScreenHeight() - metrics.buttonHintsHeight - metrics.verticalSpacing;
    const Rect textArea{metrics.contentSidePadding, y, std::max(1, pageWidth - metrics.contentSidePadding * 2),
                        std::max(1, bottom - y)};
    const int maxLines = std::max(1, textArea.height / renderer.getLineHeight(UI_10_FONT_ID));
    UITheme::drawCenteredWrappedText(renderer, textArea, UI_10_FONT_ID, y, lookupWord.c_str(), maxLines);
    const auto labels =
        mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), tr(STR_DONE), tr(STR_DICT_SWITCH), "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    return true;
  }

  if (state == LookupState::ReadError) {
    GUI.drawPopup(renderer, tr(STR_DICT_READ_FAILED));
#if CROSSINK_APP_CAP_TOUCH
    if (mappedInput.hasTouch()) {
      const Rect switchRect = dictionarySwitchTouchRect(renderer);
      renderer.drawLine(switchRect.x, switchRect.y, switchRect.x + switchRect.width, switchRect.y, true);
      const char* label = tr(STR_SWITCH_DICTIONARY);
      const int labelX =
          switchRect.x + (switchRect.width - renderer.getTextWidth(UI_10_FONT_ID, label, EpdFontFamily::BOLD)) / 2;
      const int labelY = switchRect.y + (switchRect.height - renderer.getLineHeight(UI_10_FONT_ID)) / 2;
      renderer.drawText(UI_10_FONT_ID, labelX, labelY, label, true, EpdFontFamily::BOLD);
    }
#endif
    const auto labels =
        mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), tr(STR_DONE), tr(STR_DICT_SWITCH), "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    renderer.displayBuffer(HalDisplay::FAST_REFRESH);
    return true;
  }

  return false;
}

const char* DictionaryLookupController::getFailureMessage() const {
  if (state == LookupState::ReadError) return tr(STR_DICT_READ_FAILED);
  if (state == LookupState::NotFound) return tr(STR_NOT_FOUND);
  return "";
}

bool DictionaryLookupController::dismissFailureForDictionarySwitch() {
  if (!hasFailureFeedback()) return false;
  state = LookupState::Idle;
  return true;
}

bool DictionaryLookupController::handleMultiSelect(WordSelectNavigator& navigator) {
  std::string msPhrase;
  const auto msAction = navigator.handleMultiSelectInput(mappedInput, msPhrase);
  if (msAction == WordSelectNavigator::MultiSelectAction::None) return false;
  switch (msAction) {
    case WordSelectNavigator::MultiSelectAction::PhraseReady:
      lookupOrPopup(msPhrase, navigator.getLookupSelectionWordCount());
      return true;
    case WordSelectNavigator::MultiSelectAction::ExitedMultiSelect:
    case WordSelectNavigator::MultiSelectAction::EnteredMultiSelect:
      owner.requestUpdate();
      return true;
    default:
      return true;
  }
}

bool DictionaryLookupController::handleConfirmLookup(const WordSelectNavigator& navigator) {
  if (!mappedInput.wasReleased(MappedInputManager::Button::Confirm)) return false;
  const auto* sel = navigator.getSelected();
  if (!sel) return true;  // consumed input even if nothing selected
  lookupOrPopup(navigator.getLookup(*sel), navigator.getLookupSelectionWordCount());
  return true;
}

void DictionaryLookupController::lookupOrPopup(const std::string& rawWord, const size_t highlightedWordCount) {
  // Several selected words are looked up as a phrase first ("ice cream"), each
  // word cleaned of its punctuation; the first word is the fallback.
  std::string phrase;
  std::string firstWord;
  if (highlightedWordCount > 1) {
    size_t start = 0;
    while (start < rawWord.size()) {
      size_t end = rawWord.find(' ', start);
      if (end == std::string::npos) end = rawWord.size();
      const std::string word = Dictionary::cleanWord(rawWord.substr(start, end - start));
      if (!word.empty()) {
        if (firstWord.empty()) firstWord = word;
        if (!phrase.empty()) phrase += ' ';
        phrase += word;
      }
      start = end + 1;
    }
  }
  if (!phrase.empty() && phrase != firstWord) {
    pendingPhraseFallback_ = firstWord;
    startLookup(phrase);
    return;
  }
  std::string cleaned = Dictionary::cleanWord(rawWord);
  if (cleaned.empty()) {
    showNoWordPopup();
  } else {
    startLookup(cleaned);
  }
}

void DictionaryLookupController::openDictionarySwitch() {
  auto picker = makeUniqueNoThrow<DictionarySelectActivity>(renderer, mappedInput, cachePath, true, true);
  if (!picker) {
    LOG_ERR("DICT", "OOM: DictionarySelectActivity");
    return;
  }

  owner.startActivityForResult(std::move(picker), [this](const ActivityResult& result) {
    if (result.isCancelled) {
      owner.requestUpdate();
      return;
    }
    const auto* selection = std::get_if<FilePathResult>(&result.data);
    if (!selection) {
      LOG_ERR("DICT", "Dictionary switch returned no path");
      owner.requestUpdate();
      return;
    }
    if (selection->path == OnlineDictionary::kSwitchPath) {
      // A word already fetched is read from the card; otherwise the device
      // is now on its way into the Wi-Fi boot.
      const std::string saved =
          OnlineDictionaryActivity::begin(renderer, mappedInput, lookupWord, cachePath);
      if (saved.empty()) {
        owner.requestUpdate();
        return;
      }
      Dictionary::setLookupDictPathOverride(saved.c_str());
      startLookup(onlinedict::normalizeWord(lookupWord), false);
      return;
    }
    Dictionary::setLookupDictPathOverride(selection->path.c_str());
    Dictionary::rememberSelectedDictPath(selection->path.c_str(), cachePath.c_str());
    startLookup(lookupWord, false);
  });
}

void DictionaryLookupController::showMemoryErrorAndReset() {
  {
    RenderLock lock;
    GUI.drawPopup(renderer, tr(STR_MEMORY_ERROR));
  }
  vTaskDelay(1000 / portTICK_PERIOD_MS);
  state = LookupState::Idle;
  owner.requestUpdate();
}

void DictionaryLookupController::showNoWordPopup() {
  {
    // Serialize with render task — see comment in startLookup() for the race this prevents.
    RenderLock lock;
    GUI.drawPopup(renderer, tr(STR_DICT_NO_WORD));
  }
  vTaskDelay(1000 / portTICK_PERIOD_MS);
  owner.requestUpdate();
}

void DictionaryLookupController::handleLookupFailed() {
  auto similar = Dictionary::findSimilar(lookupWord, 6, cachePath.c_str());
  if (!similar.empty()) {
    auto sugActivity = makeUniqueNoThrow<DictionarySuggestionsActivity>(renderer, mappedInput, std::move(similar));
    if (!sugActivity) {
      LOG_ERR("DICT", "OOM: DictionarySuggestionsActivity");
      nextIsSuggestion = false;
      showMemoryErrorAndReset();
      return;
    }
    fullScreenChildWasShown_ = true;
    owner.startActivityForResult(std::move(sugActivity), [this](const ActivityResult& result) {
      if (result.isCancelled) {
        setNotFound();
        return;
      }
      const auto& wr = std::get<WordResult>(result.data);
      startLookupAsSuggestion(wr.word);
    });
    return;
  }
  nextIsSuggestion = false;
  setNotFound();
  // Record after setNotFound() so the popup's requestUpdate() has kicked the render task —
  // the SD write below overlaps the e-ink refresh on the main task.
  LookupHistory::addWordIf(cachePath, lookupWord, LookupHistory::Status::NotFound, recordHistory_);
}

void DictionaryLookupController::showReadError() {
  nextIsSuggestion = false;
  state = LookupState::ReadError;
  owner.requestUpdate();
}

bool DictionaryLookupController::cancelCallback(void* ctx) {
  return static_cast<DictionaryLookupController*>(ctx)->lookupCancelRequested;
}

void DictionaryLookupController::runLookup() {
  DictLookupCallbacks cbs;
  cbs.ctx = this;
  cbs.shouldCancel = &DictionaryLookupController::cancelCallback;
  const std::string dictionaryPath = Dictionary::readDictPath(cachePath.c_str());
  if (!dictionaryPath.empty() && dictionaryPath != preparedQuickIndexPath &&
      Dictionary::prepareQuickIndex(cbs, cachePath.c_str())) {
    preparedQuickIndexPath = dictionaryPath;
  }
  if (lookupCancelRequested) {
    lookupCancelled = true;
    lookupDone = true;
    logDictionaryLookupTaskEnd();
    return;
  }
  foundLocation = Dictionary::locateWithStemVariants(lookupWord, &lookupMatchedStem, cbs, cachePath.c_str());
  if (!foundLocation.found && !foundLocation.readError && !lookupCancelRequested && !phraseFallbackWord_.empty()) {
    // No entry for the whole phrase: the first selected word, as before 1.3.0.
    lookupWord = phraseFallbackWord_;
    foundLocation = Dictionary::locateWithStemVariants(lookupWord, &lookupMatchedStem, cbs, cachePath.c_str());
  }
  // A dictionary picked by hand is the only one asked.
  if (SETTINGS.lookInOtherDictionaries && !foundLocation.found && !Dictionary::hasLookupDictPathOverride()) {
    for (const std::string& path : otherDictionaries_) {
      if (lookupCancelRequested) break;
      if (path == dictionaryPath) continue;
      Dictionary::setLookupDictPathOverride(path.c_str());
      Dictionary::prepareQuickIndex(cbs, cachePath.c_str());
      bool matchedStem = false;
      DictLocation other = Dictionary::locateWithStemVariants(lookupWord, &matchedStem, cbs, cachePath.c_str());
      Dictionary::clearLookupDictPathOverride();
      if (!other.found) continue;
      foundLocation = std::move(other);
      lookupMatchedStem = matchedStem;
      break;
    }
  }
  lookupReadError = foundLocation.readError;
  lookupCancelled = lookupCancelRequested.load();
  lookupDone = true;
  logDictionaryLookupTaskEnd();
  // Don't call requestUpdate(true) here - it triggers an unnecessary e-ink refresh
  // of the word select activity before transitioning to the definition activity.
  // The main loop polls lookupDone every ~10ms, so response time is still fast.
}
