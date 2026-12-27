#include "TxtReaderActivity.h"

#include <BidiUtils.h>
#include <FontCacheManager.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Memory.h>
#include <Serialization.h>
#include <TxtLayout.h>
#include <Utf8.h>

#include <algorithm>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "EpubReaderPercentSelectionActivity.h"
#include "GlobalActions.h"
#include "MappedInputManager.h"
#include "QuickActions.h"
#include "ReaderUtils.h"
#include "RecentBooksStore.h"
#include "SdCardFontSystem.h"
#include "XtcReaderChapterSelectionActivity.h"
#include "XtcReaderMenuActivity.h"
#include "activities/boot_sleep/SleepCoverAssets.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/AtomicFile.h"

namespace {
constexpr size_t CHUNK_SIZE = 8 * 1024;  // 8KB chunk for reading
constexpr unsigned long LONG_PRESS_MENU_MS = 600;
// Cache file magic and version
constexpr uint32_t CACHE_MAGIC = 0x54585449;  // "TXTI"
constexpr uint8_t CACHE_VERSION = 4;          // Increment when cache format changes
constexpr uint32_t MAX_CACHE_PAGES = 65535;   // Sanity cap to prevent unbounded reserve()

// Parses and word-wraps lines from a file chunk into outLines.
// Returns the number of bytes consumed from the start of buffer.
size_t parseAndWrapLines(const uint8_t* buffer, size_t chunkSize, size_t fileOffset, size_t fileSize, int linesPerPage,
                         GfxRenderer& renderer, int fontId, int vw, std::vector<std::string>& outLines) {
  size_t pos = 0;
  while (pos < chunkSize && static_cast<int>(outLines.size()) < linesPerPage) {
    size_t lineEnd = pos;
    while (lineEnd < chunkSize && buffer[lineEnd] != '\n') lineEnd++;
    bool lineComplete = (lineEnd < chunkSize) || (fileOffset + lineEnd >= fileSize);
    if (!lineComplete && !outLines.empty()) break;

    size_t lineContentLen = lineEnd - pos;
    bool hasCR = (lineContentLen > 0 && buffer[pos + lineContentLen - 1] == '\r');
    size_t displayLen = hasCR ? lineContentLen - 1 : lineContentLen;
    std::string line(reinterpret_cast<const char*>(buffer + pos), displayLen);
    size_t lineBytePos = 0;

    do {
      if (line.empty()) {
        outLines.emplace_back();
        break;
      }

      const size_t breakPos = TxtLayout::wrapPosition(
          line, [&](const std::string& piece) { return renderer.getTextWidth(fontId, piece.c_str()) <= vw; });
      outLines.push_back(line.substr(0, breakPos));
      size_t skipChars = breakPos;
      if (breakPos < line.length() && line[breakPos] == ' ') skipChars++;
      lineBytePos += skipChars;
      line.erase(0, skipChars);
    } while (!line.empty() && static_cast<int>(outLines.size()) < linesPerPage);

    if (line.empty()) {
      pos = lineEnd + 1;
    } else {
      pos = pos + lineBytePos;
      break;
    }
  }
  if (pos == 0 && !outLines.empty()) {
    pos = 1;
  }
  return pos;
}

int getReaderLineHeight(const GfxRenderer& renderer, const int fontId) {
  return std::max(1, static_cast<int>(renderer.getLineHeight(fontId) * SETTINGS.getReaderLineCompression() + 0.5f));
}

struct PageLayout {
  int fontId = 0;
  int marginTop = 0;
  int marginLeft = 0;
  int width = 0;
  int lineHeight = 1;
  int linesPerPage = 1;
};

PageLayout currentPageLayout(const GfxRenderer& renderer) {
  PageLayout layout;
  int marginRight = 0;
  int marginBottom = 0;
  renderer.getOrientedViewableTRBL(&layout.marginTop, &marginRight, &marginBottom, &layout.marginLeft);
  layout.marginLeft += SETTINGS.screenMarginHorizontal;
  marginRight += SETTINGS.screenMarginHorizontal;
  const int verticalMargin = SETTINGS.screenMarginVertical;
  const int topStatusBarHeight = ReaderUtils::getTopStatusBarReservedHeight(renderer);
  layout.marginTop += topStatusBarHeight > 0
                          ? std::max(verticalMargin, topStatusBarHeight + ReaderUtils::TOP_STATUS_BAR_TEXT_PADDING)
                          : verticalMargin;
  marginBottom +=
      std::max(verticalMargin, UITheme::getInstance().getStatusBarHeight() + ReaderUtils::STATUS_BAR_TEXT_PADDING);
  layout.fontId = SETTINGS.getReaderFontId();
  layout.width = renderer.getScreenWidth() - layout.marginLeft - marginRight;
  layout.lineHeight = getReaderLineHeight(renderer, layout.fontId);
  layout.linesPerPage =
      std::max(1, (renderer.getScreenHeight() - layout.marginTop - marginBottom) / layout.lineHeight);
  return layout;
}

// Justified text is left as it is: that would need wider word spaces.
void drawLines(const GfxRenderer& renderer, const PageLayout& layout, const std::vector<std::string>& lines) {
  int y = layout.marginTop;
  for (const auto& line : lines) {
    if (!line.empty()) {
      const bool toRight = SETTINGS.paragraphAlignment == CrossPointSettings::RIGHT_ALIGN ||
                           (SETTINGS.paragraphAlignment != CrossPointSettings::CENTER_ALIGN &&
                            BidiUtils::startsWithRtl(line.c_str(), BidiUtils::RTL_PARAGRAPH_PROBE_DEPTH));
      int x = layout.marginLeft;
      if (toRight || SETTINGS.paragraphAlignment == CrossPointSettings::CENTER_ALIGN) {
        const int spare =
            layout.width - renderer.getTextAdvanceX(layout.fontId, line.c_str(), EpdFontFamily::REGULAR);
        x += toRight ? spare : spare / 2;
      }
      renderer.drawText(layout.fontId, x, y, line.c_str(), ReaderUtils::readerForegroundBlack());
    }
    y += layout.lineHeight;
  }
}

void drawToast(const GfxRenderer& renderer, const char* msg) {
  constexpr int toastPadX = 20;
  constexpr int toastPadY = 12;
  const bool toastBackgroundBlack = ReaderUtils::readerForegroundBlack();
  const int msgW = renderer.getTextWidth(UI_10_FONT_ID, msg);
  const int msgH = renderer.getLineHeight(UI_10_FONT_ID);
  const int toastW = msgW + toastPadX * 2;
  const int toastH = msgH + toastPadY * 2;
  const int toastX = (renderer.getScreenWidth() - toastW) / 2;
  const int toastY = (renderer.getScreenHeight() - toastH) / 2;
  renderer.fillRect(toastX, toastY, toastW, toastH, toastBackgroundBlack);
  renderer.drawRect(toastX, toastY, toastW, toastH, !toastBackgroundBlack);
  renderer.drawText(UI_10_FONT_ID, toastX + toastPadX, toastY + toastPadY, msg, !toastBackgroundBlack);
  renderer.displayBuffer();
}
}  // namespace

void TxtReaderActivity::onEnter() {
  Activity::onEnter();

  if (!txt) {
    return;
  }

  sdFontSystem.ensureLoaded(renderer);
  ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);

  // Activate reader-specific front button mapping (if configured).
  mappedInput.setReaderMode(true);

  txt->setupCacheDir();

  // Save current txt as last opened file and add to recent books
  auto filePath = txt->getPath();
  auto fileName = filePath.substr(filePath.rfind('/') + 1);
  APP_STATE.openEpubPath = filePath;
  APP_STATE.saveToFile();
  SleepCoverAssets::prepareTxt(*txt);
  const std::string coverBmpPath = Storage.exists(txt->getCoverBmpPath().c_str()) ? txt->getCoverBmpPath() : "";
  if (!skipRecentBookUpdateOnEntry) {
    RECENT_BOOKS.addOrUpdateBook(filePath, fileName, "", coverBmpPath);
  }

  // Trigger first update
  requestUpdate();
}

void TxtReaderActivity::onExit() {
  ReaderUtils::applyTextLook(renderer, false, /*reading=*/false);
  mappedInput.setReaderTouchscreenOverride(false);
  Activity::onExit();
  if (auto* fontCache = renderer.getFontCacheManager()) {
    fontCache->releaseSdFontCaches();
  }

  // Deactivate reader-specific front button mapping.
  mappedInput.setReaderMode(false);

  if (!flushQueuedProgress()) {
    LOG_ERR("TRS", "Failed to flush debounced reader progress on exit");
  }

  // Reset orientation back to portrait for the rest of the UI
  renderer.setOrientation(GfxRenderer::Orientation::Portrait);

  pageOffsets.clear();
  currentPageLines.clear();
  APP_STATE.readerActivityLoadCount = 0;
  APP_STATE.saveToFile();
  txt.reset();
}

void TxtReaderActivity::openReaderMenu() {
  if (!txt) return;
  using Action = XtcReaderMenuActivity::MenuAction;
  std::vector<XtcReaderMenuActivity::MenuItem> items{{Action::SELECT_CHAPTER, StrId::STR_SELECT_CHAPTER},
                                                     {Action::GO_TO_PERCENT, StrId::STR_GO_TO_PERCENT},
                                                     {Action::SEND_NEARBY_BOOK, StrId::STR_SEND_NEARBY_BOOK}};
  if (mappedInput.hasTouchHardware()) items.push_back({Action::DISABLE_TOUCHSCREEN, StrId::STR_DISABLE_TOUCHSCREEN});
  auto menu = makeUniqueNoThrow<XtcReaderMenuActivity>(renderer, mappedInput, txt->getTitle(), std::move(items));
  if (!menu) {
    LOG_ERR("TRS", "OOM: TXT reader menu");
    return;
  }
  startActivityForResult(std::move(menu), [this](const ActivityResult& result) {
    const auto* choice = std::get_if<MenuResult>(&result.data);
    if (result.isCancelled || !choice || !txt) {
      requestUpdate();
      return;
    }
    switch (static_cast<Action>(choice->action)) {
      case Action::SELECT_CHAPTER:
        openChapterSelection();
        break;
      case Action::GO_TO_PERCENT:
        openPercentSelection();
        break;
      case Action::SEND_NEARBY_BOOK:
        saveProgress(currentPage);
        activityManager.goToNearbyBookSend(txt->getPath(), true);
        break;
      default:
        requestUpdate();
        break;
    }
  });
}

void TxtReaderActivity::openChapterSelection() {
  constexpr size_t MAX_CHAPTERS = 1000;  // 8 bytes each
  {
    RenderLock lock(*this);
    if (!initialized) return;
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
  }
  auto chapters = std::make_shared<std::vector<TxtLayout::Chapter>>(txt->findChapters(MAX_CHAPTERS));
  const size_t count = chapters->size();
  const size_t offset = pageOffsets.empty() ? 0 : pageOffsets[std::clamp(currentPage, 0, totalPages - 1)];
  // The chapter that contains the start of this page, or that starts on it.
  const auto next = std::find_if(chapters->begin(), chapters->end(), [&](const TxtLayout::Chapter& chapter) {
    return chapter.offset > offset && pageForOffset(chapter.offset) > currentPage;
  });
  const size_t current = next == chapters->begin() ? 0 : static_cast<size_t>(next - chapters->begin()) - 1;
  const auto loadChapters = [this, chapters](const size_t first, xtc::ChapterInfo* out, const size_t wanted) {
    size_t loaded = 0;
    for (; loaded < wanted && first + loaded < chapters->size(); loaded++) {
      const TxtLayout::Chapter& chapter = (*chapters)[first + loaded];
      xtc::ChapterInfo& info = out[loaded];
      info = xtc::ChapterInfo{};
      info.startPage = static_cast<uint16_t>(pageForOffset(chapter.offset));
      const size_t length = std::min<size_t>(chapter.length, sizeof(info.name) - 1);
      if (!txt->readContent(reinterpret_cast<uint8_t*>(info.name), chapter.offset, length)) break;
      std::string name(info.name, length);
      name.resize(utf8SafeTruncateBuffer(name.data(), static_cast<int>(length)));
      if (chapter.offset == 0 && name.starts_with("\xEF\xBB\xBF")) name.erase(0, 3);
      const size_t start = name.find_first_not_of(" \t");
      const size_t end = name.find_last_not_of(" \t\r");
      snprintf(info.name, sizeof(info.name), "%s",
               start == std::string::npos ? "" : name.substr(start, end - start + 1).c_str());
    }
    return loaded;
  };
  startActivityForResult(
      std::make_unique<XtcReaderChapterSelectionActivity>(renderer, mappedInput, loadChapters, count, current),
      [this](const ActivityResult& result) {
        const auto* target = std::get_if<PageResult>(&result.data);
        if (!result.isCancelled && target) currentPage = static_cast<int>(target->page);
        requestUpdate();
      });
}

void TxtReaderActivity::openPercentSelection() {
  startActivityForResult(
      std::make_unique<EpubReaderPercentSelectionActivity>(renderer, mappedInput,
                                                           (currentPage + 1) * 100.0f / std::max(1, totalPages)),
      [this](const ActivityResult& result) {
        const auto* target = std::get_if<PercentResult>(&result.data);
        if (!result.isCancelled && target) {
          currentPage = static_cast<int>(pageForPercent(target->percent, static_cast<uint32_t>(totalPages)));
        }
        requestUpdate();
      });
}

bool TxtReaderActivity::handleFrontlightPanelResult(const FrontlightPanelResult& result) {
  if (result.action != FrontlightPanelAction::SendNearbyBook || !txt) return false;
  saveProgress(currentPage);
  return activityManager.goToNearbyBookSend(txt->getPath(), true);
}

void TxtReaderActivity::loop() {
  if (quickActionsPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return;
#if CROSSINK_APP_CAP_TOUCH
  if (handlePinchFontResize()) return;
#endif
  const auto touch = ReaderUtils::detectTouchPageTurn(renderer, mappedInput);
  if (touch.tapped &&
      (ReaderUtils::isBottomStatusBarTap(renderer, touch.y, UITheme::getInstance().getStatusBarHeight()) ||
       ReaderUtils::isTopStatusBarTap(renderer, touch.y,
                                      UITheme::getReaderStatusBarHeight(ReaderStatusBarPosition::Top)))) {
    if (SETTINGS.tapToHideStatusBar) {
      statusBarVisible = !statusBarVisible;
      requestUpdate();
    }
    return;
  }
  if (consumeLongPowerButtonRelease()) {
    return;
  }
  if (executePowerButtonAction()) {
    return;
  }

  if (longPressMenuHandled) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) ||
        !mappedInput.isPressed(MappedInputManager::Button::Confirm)) {
      longPressMenuHandled = false;
    }
    return;
  }

  if (SETTINGS.longPressMenuAction == CrossPointSettings::LONG_MENU_CHANGE_FONT &&
      mappedInput.isPressed(MappedInputManager::Button::Confirm) && mappedInput.getHeldTime() >= LONG_PRESS_MENU_MS) {
    longPressMenuHandled = true;
    cycleReaderFont();
    return;
  }

  if (SETTINGS.longPressMenuAction == CrossPointSettings::LONG_MENU_LIBRARY &&
      mappedInput.getHeldTime() >= LONG_PRESS_MENU_MS &&
      (mappedInput.isPressed(MappedInputManager::Button::Confirm) ||
       mappedInput.wasReleased(MappedInputManager::Button::Confirm))) {
    longPressMenuHandled = mappedInput.isPressed(MappedInputManager::Button::Confirm);
    mappedInput.suppressNextConfirmRelease();
    activityManager.goToLibrary();
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    openReaderMenu();
    return;
  }

  if (longPressBackHandled) {
    if (mappedInput.wasReleased(MappedInputManager::Button::Back) ||
        !mappedInput.isPressed(MappedInputManager::Button::Back)) {
      longPressBackHandled = false;
    }
    return;
  }

  if (!longPressBackHandled && mappedInput.isPressed(MappedInputManager::Button::Back) &&
      mappedInput.getHeldTime() >= ReaderUtils::GO_HOME_MS) {
    longPressBackHandled = true;
    mappedInput.suppressNextBackRelease();
    executeLongPressBackAction();
    return;
  }

  // Short press BACK goes directly to home
  if (!touch.prev && !touch.next && mappedInput.wasReleased(MappedInputManager::Button::Back) &&
      mappedInput.getHeldTime() < ReaderUtils::GO_HOME_MS) {
    onGoHome();
    return;
  }

  const auto side = sideButtonShortcuts.update(mappedInput, millis());
  if (SideButtonShortcuts::shouldConsume(side, mappedInput)) {
    if (side.triggered) {
      if (side.longPress)
        mappedInput.suppressNextSideRelease(side.up ? MappedInputManager::Button::Up
                                                    : MappedInputManager::Button::Down);
      switch (side.action) {
        case CrossPointSettings::PAGE_TURN:
          if (currentPage < totalPages - 1) {
            currentPage++;
            requestUpdate();
          }
          break;
        case CrossPointSettings::SIDE_INCREASE_FONT:
        case CrossPointSettings::SIDE_DECREASE_FONT:
          changeReaderFontSize(side.action == CrossPointSettings::SIDE_INCREASE_FONT);
          break;
        case CrossPointSettings::SIDE_ROTATE_COUNTERCLOCKWISE:
        case CrossPointSettings::SIDE_ROTATE_CLOCKWISE:
          handleTwoFingerRotation(side.action == CrossPointSettings::SIDE_ROTATE_CLOCKWISE);
          break;
        case CrossPointSettings::SIDE_ROTATE_FLIP:
          applyReaderOrientation(ReaderUtils::flippedOrientation(SETTINGS.orientation));
          break;
        case CrossPointSettings::SIDE_PREVIOUS_CHAPTER:
        case CrossPointSettings::SIDE_NEXT_CHAPTER:
        case CrossPointSettings::IGNORE:
          // Plain text has no chapter model.
          break;
        default: {
          const auto action = static_cast<CrossPointSettings::SHORT_PWRBTN>(side.action);
          if (action == CrossPointSettings::QUICK_LOCK)
            handleGlobalPowerButtonAction(action, SideButtonShortcuts::quickLockTrigger(side));
          else if (!handleShortcutAction(action))
            handleGlobalPowerButtonAction(action);
          break;
        }
      }
    }
    return;
  }

  const bool frontLongPressChangesFont = SETTINGS.longPressButtonBehavior == CrossPointSettings::FONT_SIZE_CHANGE;
  if (SETTINGS.longPressButtonBehavior == CrossPointSettings::ORIENTATION_CHANGE || frontLongPressChangesFont) {
    const bool leftReleased = mappedInput.wasReleased(MappedInputManager::Button::Left);
    const bool rightReleased = mappedInput.wasReleased(MappedInputManager::Button::Right);
    if (frontButtonLongPressHandled && (leftReleased || rightReleased)) {
      frontButtonLongPressHandled = false;
      return;
    }

    const bool longPressReady = mappedInput.getHeldTime() > ReaderUtils::SKIP_HOLD_MS;
    const bool prevLongPressed = longPressReady && mappedInput.isPressed(MappedInputManager::Button::Left);
    const bool nextLongPressed = longPressReady && mappedInput.isPressed(MappedInputManager::Button::Right);
    if (!frontButtonLongPressHandled && (prevLongPressed || nextLongPressed)) {
      frontButtonLongPressHandled = true;
      if (frontLongPressChangesFont) {
        changeReaderFontSize(/*larger=*/nextLongPressed);
        return;
      }

      handleTwoFingerRotation(/*clockwise=*/prevLongPressed);
      return;
    }
  }

  auto [prevTriggered, nextTriggered, fromSideBtn, fromTilt] = ReaderUtils::detectPageTurn(mappedInput);
  prevTriggered = prevTriggered || touch.prev;
  nextTriggered = nextTriggered || touch.next;
  (void)fromSideBtn;
  (void)fromTilt;
  if (!prevTriggered && !nextTriggered) {
    return;
  }

  if (prevTriggered && currentPage > 0) {
    currentPage--;
    requestUpdate();
  } else if (nextTriggered) {
    if (currentPage < totalPages - 1) {
      currentPage++;
      requestUpdate();
    }
  }
}

bool TxtReaderActivity::changeReaderFontSize(const bool larger, const FontSizeStepMode mode) {
  if (!sdFontSystem.changeReaderFontSize(larger, mode)) return false;
  rebuildTextLayout();
  return true;
}

void TxtReaderActivity::cycleReaderFont() {
  const CrossPointSettings::FONT_SIZE effectiveSize = SETTINGS.getEffectiveReaderFontSize();
  SETTINGS.fontFamily = (SETTINGS.fontFamily + 1) % CrossPointSettings::FONT_FAMILY_COUNT;
  SETTINGS.sdFontFamilyName[0] = '\0';
  SETTINGS.readerFontPointSize = CrossPointSettings::getReaderFontPointSize(effectiveSize);
  rebuildTextLayout();
}

void TxtReaderActivity::rebuildTextLayout() {
  if (!SETTINGS.saveToFile()) {
    LOG_ERR("TXT", "Failed to save reader font setting");
  }
  sdFontSystem.ensureLoaded(renderer);
  {
    RenderLock lock(*this);
    invalidateLayout();
  }
  requestUpdate();
}

// The page numbers change with the layout, the place in the text does not.
void TxtReaderActivity::invalidateLayout() {
  // Same page as after the last change: keep the exact place, or every change would slip back a little.
  if (initialized && currentPage != resumedPage && currentPage < static_cast<int>(pageOffsets.size())) {
    resumeOffset = pageOffsets[currentPage];
  }
  pageOffsets.clear();
  currentPageLines.clear();
  initialized = false;
}

int TxtReaderActivity::pageForOffset(const size_t offset) const {
  const auto next = std::upper_bound(pageOffsets.begin(), pageOffsets.end(), offset);
  return std::max(0, static_cast<int>(next - pageOffsets.begin()) - 1);
}

#if CROSSINK_APP_CAP_TOUCH
bool TxtReaderActivity::handlePinchFontResize() {
  if (!SETTINGS.pinchFontResizeEnabled || !SETTINGS.touchReaderControls || !mappedInput.supportsMultiTouch()) {
    resetPinchFontGesture();
    return false;
  }

  int x1 = 0;
  int y1 = 0;
  int x2 = 0;
  int y2 = 0;
  if (!mappedInput.getTwoFingerTouch(x1, y1, x2, y2)) {
    resetPinchFontGesture();
    return false;
  }

  const auto action = pinchFontGesture.update(x1, y1, x2, y2);
  if (action == ReaderPinchGesture::Action::None) return true;

  mappedInput.suppressCurrentTouchContact();
  changeReaderFontSize(action == ReaderPinchGesture::Action::Increase, FontSizeStepMode::Clamp);
  return true;
}

void TxtReaderActivity::resetPinchFontGesture() { pinchFontGesture.reset(); }
#endif

bool TxtReaderActivity::handleTwoFingerSwipeAction(const CrossPointSettings::TWO_FINGER_SWIPE_ACTION action) {
  if (action != CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_FONT_SIZE &&
      action != CrossPointSettings::TWO_FINGER_SWIPE_DECREASE_FONT_SIZE) {
    // TXT has no chapter model; ActivityManager still consumes configured
    // chapter swipes so they cannot fall through as one-finger navigation.
    return true;
  }

  changeReaderFontSize(action == CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_FONT_SIZE, FontSizeStepMode::Clamp);
  return true;
}

bool TxtReaderActivity::handleTwoFingerRotation(const bool clockwise) {
  return applyReaderOrientation(ReaderUtils::rotatedOrientation(SETTINGS.orientation, clockwise));
}

bool TxtReaderActivity::applyReaderOrientation(const uint8_t orientation) {
  SETTINGS.orientation = orientation;
  SETTINGS.saveToFile();
  {
    RenderLock lock(*this);
    ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);
    invalidateLayout();
  }
  requestUpdate();
  return true;
}

void TxtReaderActivity::toggleDarkMode() {
  SETTINGS.screenInverted = !SETTINGS.screenInverted;
  SETTINGS.saveToFile();
  requestUpdate();
}

bool TxtReaderActivity::consumeLongPowerButtonRelease() {
  if (!longPowerButtonHandled) {
    return false;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Power) ||
      !mappedInput.isPressed(MappedInputManager::Button::Power)) {
    longPowerButtonHandled = false;
    return true;
  }

  return false;
}

bool TxtReaderActivity::consumeLongPowerButtonHold() {
  if (longPowerButtonHandled || !mappedInput.isPressed(MappedInputManager::Button::Power) ||
      mappedInput.getHeldTime() < SETTINGS.getPowerButtonLongPressDuration()) {
    return false;
  }

  longPowerButtonHandled = true;
  return true;
}

bool TxtReaderActivity::supportsQuickAction(const CrossPointSettings::SHORT_PWRBTN action) {
  switch (action) {
    case CrossPointSettings::SHORT_PWRBTN::PREVIOUS_PAGE:
    case CrossPointSettings::SHORT_PWRBTN::SLEEP:
    case CrossPointSettings::SHORT_PWRBTN::FORCE_REFRESH:
    case CrossPointSettings::SHORT_PWRBTN::FILE_TRANSFER:
    case CrossPointSettings::SHORT_PWRBTN::CALIBRE_WIRELESS:
    case CrossPointSettings::SHORT_PWRBTN::JOIN_NETWORK:
    case CrossPointSettings::SHORT_PWRBTN::CREATE_HOTSPOT:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_DARK_MODE:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FONT:
    case CrossPointSettings::SHORT_PWRBTN::FILE_BROWSER:
    case CrossPointSettings::SHORT_PWRBTN::LIBRARY:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FRONTLIGHT:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_TOUCHSCREEN:
      return true;
    default:
      return false;
  }
}

bool TxtReaderActivity::executeReaderShortcutAction(const CrossPointSettings::SHORT_PWRBTN action) {
  switch (action) {
    case CrossPointSettings::SHORT_PWRBTN::PREVIOUS_PAGE:
      if (currentPage > 0) {
        currentPage--;
        requestUpdate();
      }
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FONT:
      cycleReaderFont();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FILE_TRANSFER:
      activityManager.goToFileTransfer(txt ? txt->getPath() : "");
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CALIBRE_WIRELESS:
      activityManager.goToCalibreWireless(txt ? txt->getPath() : "");
      return true;
    case CrossPointSettings::SHORT_PWRBTN::JOIN_NETWORK:
      activityManager.goToJoinNetworkFileTransfer(txt ? txt->getPath() : "");
      return true;
    case CrossPointSettings::SHORT_PWRBTN::CREATE_HOTSPOT:
      activityManager.goToHotspotFileTransfer(txt ? txt->getPath() : "");
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_DARK_MODE:
      toggleDarkMode();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::FILE_BROWSER:
      activityManager.goToFileBrowser(txt ? txt->getPath() : "");
      return true;
    case CrossPointSettings::SHORT_PWRBTN::LIBRARY:
      activityManager.goToLibrary();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_HOME_BUTTON_IN_READER:
      toggleHomeButtonInReader();
      return true;
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_FRONTLIGHT:
    case CrossPointSettings::SHORT_PWRBTN::TOGGLE_TOUCHSCREEN:
      return handleGlobalPowerButtonAction(action);
    default:
      return false;
  }
}

bool TxtReaderActivity::executePowerButtonAction() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Power) &&
      mappedInput.getHeldTime() < SETTINGS.getPowerButtonLongPressDuration()) {
    return executeReaderShortcutAction(static_cast<CrossPointSettings::SHORT_PWRBTN>(SETTINGS.shortPwrBtn));
  }

  const auto longPowerAction = static_cast<CrossPointSettings::SHORT_PWRBTN>(SETTINGS.longPwrBtn);
  if (longPowerAction == CrossPointSettings::SHORT_PWRBTN::PAGE_TURN || !consumeLongPowerButtonHold()) {
    return false;
  }

  if (executeReaderShortcutAction(longPowerAction)) {
    // Reader long-press actions execute while Power is still held. Consume its
    // later release so the app-wide shortcut dispatcher cannot run it again.
    mappedInput.suppressNextPowerRelease();
    return true;
  }

  return false;
}

void TxtReaderActivity::toggleHomeButtonInReader() {
  if (!mappedInput.hasHomeKey()) return;
  SETTINGS.homeButtonInReaderEnabled = SETTINGS.homeButtonInReaderEnabled ? 0 : 1;
  if (!SETTINGS.saveToFile()) {
    LOG_ERR("TXT", "Failed to save Home button reader setting");
  }
  mappedInput.clearDeferredHomeGesture();
  drawToast(renderer, SETTINGS.homeButtonInReaderEnabled ? tr(STR_HOME_BUTTON_ENABLED) : tr(STR_HOME_BUTTON_DISABLED));
  delay(1000);
  requestUpdate();
}

bool TxtReaderActivity::executeLongPressBackAction() {
  switch (static_cast<CrossPointSettings::LONG_PRESS_MENU_ACTION>(SETTINGS.longPressBackAction)) {
    case CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_SLEEP:
      enterDeepSleep();
      return true;
    case CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_CHANGE_FONT:
      cycleReaderFont();
      return true;
    case CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_REFRESH_SCREEN:
      prepareManualRefresh();
      requestUpdate();
      return true;
    case CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_FILE_TRANSFER:
      activityManager.goToFileTransfer(txt ? txt->getPath() : "");
      return true;
    case CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_CALIBRE_WIRELESS:
      activityManager.goToCalibreWireless(txt ? txt->getPath() : "");
      return true;
    case CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_JOIN_NETWORK:
      activityManager.goToJoinNetworkFileTransfer(txt ? txt->getPath() : "");
      return true;
    case CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_CREATE_HOTSPOT:
      activityManager.goToHotspotFileTransfer(txt ? txt->getPath() : "");
      return true;
    case CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_TOGGLE_DARK_MODE:
      toggleDarkMode();
      return true;
    case CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_FILE_BROWSER:
      activityManager.goToFileBrowser(txt ? txt->getPath() : "");
      return true;
    case CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_LIBRARY:
      activityManager.goToLibrary();
      return true;
    case CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_CREATE_CLIPPING:
      return false;
    default:
      return false;
  }
}

bool TxtReaderActivity::handleShortcutAction(const uint8_t action) {
  return executeReaderShortcutAction(static_cast<CrossPointSettings::SHORT_PWRBTN>(action));
}

bool TxtReaderActivity::handleShortcutAction(const CrossPointSettings::SHORT_PWRBTN action) {
  if (action == CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS) {
    QuickActions::showConfiguredPopup(
        quickActionsPopup, [this] { requestUpdate(); },
        [this](const auto quickAction) {
          mappedInput.setReaderTouchscreenOverride(false);
          dispatchShortcutAction(quickAction);
        },
        [](const auto quickAction) { return supportsQuickAction(quickAction); });
    if (quickActionsPopup.isActive()) {
      mappedInput.setReaderTouchscreenOverride(true);
      quickActionsPopup.setCancelCallback([this] { mappedInput.setReaderTouchscreenOverride(false); });
    }
    return true;
  }
  return executeReaderShortcutAction(action);
}

void TxtReaderActivity::initializeReader() {
  if (initialized) {
    return;
  }

  // Store current settings for cache validation
  cachedFontId = SETTINGS.getReaderFontId();
  cachedVerticalMargin = SETTINGS.screenMarginVertical;
  cachedHorizontalMargin = SETTINGS.screenMarginHorizontal;
  cachedParagraphAlignment = SETTINGS.paragraphAlignment;
  cachedTopStatusBarHeight = ReaderUtils::getTopStatusBarReservedHeight(renderer);
  cachedBottomStatusBarHeight = UITheme::getInstance().getStatusBarHeight();

  const PageLayout layout = currentPageLayout(renderer);
  viewportWidth = layout.width;
  linesPerPage = layout.linesPerPage;

  // Try to load cached page index first
  if (!loadPageIndexCache()) {
    // Cache not found, build page index
    buildPageIndex();
  }

  if (!resumeOffset) resumeOffset = loadSavedOffset();
  currentPage = pageForOffset(*resumeOffset);
  resumedPage = currentPage;

  initialized = true;
}

void TxtReaderActivity::buildPageIndex() {
  pageOffsets.clear();
  pageOffsets.push_back(0);  // First page starts at offset 0

  size_t offset = 0;
  const size_t fileSize = txt->getFileSize();

  GUI.drawPopup(renderer, tr(STR_INDEXING));

  while (offset < fileSize) {
    std::vector<std::string> tempLines;
    size_t nextOffset = offset;

    if (!loadPageAtOffset(offset, tempLines, nextOffset)) {
      break;
    }

    if (nextOffset <= offset) {
      // No progress made, avoid infinite loop
      break;
    }

    offset = nextOffset;
    if (offset < fileSize) {
      pageOffsets.push_back(offset);
    }

    // Yield to other tasks periodically
    if (pageOffsets.size() % 20 == 0) {
      vTaskDelay(1);
    }
  }

  totalPages = pageOffsets.size();
  // After a read error the index is incomplete: show what there is, but do not keep it.
  if (offset >= fileSize) savePageIndexCache();
}

bool TxtReaderActivity::loadPageAtOffset(size_t offset, std::vector<std::string>& outLines, size_t& nextOffset) {
  outLines.clear();
  const size_t fileSize = txt->getFileSize();

  if (offset >= fileSize) {
    return false;
  }

  // Read a chunk from file
  size_t chunkSize = std::min(CHUNK_SIZE, fileSize - offset);
  auto* buffer = static_cast<uint8_t*>(malloc(chunkSize + 1));
  if (!buffer) {
    LOG_ERR("TRS", "Failed to allocate %zu bytes", chunkSize);
    return false;
  }

  if (!txt->readContent(buffer, offset, chunkSize)) {
    free(buffer);
    return false;
  }
  buffer[chunkSize] = '\0';

  // Prime the SD card font's advance table before the wrap helper starts
  // measuring strings. This avoids on-demand SD glyph lookups for every width
  // check while preserving the shared parseAndWrapLines() implementation.
  if (renderer.isSdCardFont(cachedFontId)) {
    renderer.ensureSdCardFontReady(cachedFontId, reinterpret_cast<const char*>(buffer), /*styleMask=*/0x01);
  }

  size_t pos = parseAndWrapLines(buffer, chunkSize, offset, fileSize, linesPerPage, renderer, cachedFontId,
                                 viewportWidth, outLines);
  nextOffset = offset + pos;
  if (nextOffset > fileSize) {
    nextOffset = fileSize;
  }

  free(buffer);

  return !outLines.empty();
}

void TxtReaderActivity::render(RenderLock&&) {
  ReaderUtils::applyTextLook(renderer, /*spaceLetters=*/false);
  if (!txt) {
    return;
  }
  if (quickActionsPopup.processRender(renderer, mappedInput)) {
    return;
  }

  if (initialized && (cachedTopStatusBarHeight != ReaderUtils::getTopStatusBarReservedHeight(renderer) ||
                      cachedBottomStatusBarHeight != UITheme::getInstance().getStatusBarHeight())) {
    invalidateLayout();
  }
  if (!initialized) initializeReader();

  if (txt->getFileSize() == 0) {
    renderer.clearScreen(ReaderUtils::readerBackgroundColor());
    renderer.drawCenteredText(UI_12_FONT_ID, 300, tr(STR_EMPTY_FILE), ReaderUtils::readerForegroundBlack(),
                              EpdFontFamily::BOLD);
    renderer.displayBuffer();
    return;
  }

  // Bounds check
  if (currentPage < 0) currentPage = 0;
  if (currentPage >= totalPages) currentPage = totalPages - 1;

  // Load current page content
  size_t offset = pageOffsets[currentPage];
  size_t nextOffset;
  currentPageLines.clear();
  loadPageAtOffset(offset, currentPageLines, nextOffset);

  renderer.clearScreen(ReaderUtils::readerBackgroundColor());
  renderPage();

  if (!queueProgressSave()) {
    LOG_ERR("TRS", "Failed to save debounced reader progress");
  }
}

void TxtReaderActivity::renderPage() {
  const PageLayout layout = currentPageLayout(renderer);
  const auto renderLines = [&]() { drawLines(renderer, layout, currentPageLines); };

  // Font prewarm: scan pass accumulates text, then prewarm, then real render
  auto* fcm = renderer.getFontCacheManager();
  auto scope = fcm->createPrewarmScope();
  renderLines();  // scan pass — text accumulated, no drawing
  scope.endScanAndPrewarm();

  // BW rendering
  renderLines();
  renderStatusBar();

  const ReaderUtils::SingleRefreshScope singleRefresh(renderer, SETTINGS.textAntiAliasing);
  ReaderUtils::displayWithRefreshCycle(
      renderer, pagesUntilFullRefresh,
      renderer.combinesGrayscaleBase() ? ReaderUtils::PageRefresh::GrayscaleBase : ReaderUtils::PageRefresh::Blocking);

  if (SETTINGS.textAntiAliasing) {
    ReaderUtils::renderAntiAliased(renderer, [&renderLines]() { renderLines(); });
  }
  // scope destructor clears font cache via FontCacheManager
}

void TxtReaderActivity::renderStatusBar() const {
  if (!statusBarVisible) {
    return;
  }

  const float progress = totalPages > 0 ? (currentPage + 1) * 100.0f / totalPages : 0;
  const auto needsTitle = [](const ReaderStatusBarConfig& bar) {
    return bar.contains(ReaderStatusBarItem::TitleBook) || bar.contains(ReaderStatusBarItem::TitleChapter);
  };
  std::string title;
  if (needsTitle(SETTINGS.readerStatusBar(ReaderStatusBarPosition::Top)) ||
      needsTitle(SETTINGS.readerStatusBar(ReaderStatusBarPosition::Bottom))) {
    title = txt->getTitle();
  }
  ReaderStatusBarContent content;
  content.bookProgress = progress;
  content.chapterPage = currentPage + 1;
  content.chapterPageCount = totalPages;
  content.bookTitle = title.c_str();
  // TXT has no chapter metadata; preserve its existing title fallback.
  content.chapterTitle = content.bookTitle;
  content.darkMode = ReaderUtils::readerDarkModeEnabled();
  GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Top, content);
  GUI.drawReaderStatusBar(renderer, ReaderStatusBarPosition::Bottom, content);
}

bool TxtReaderActivity::getFrontlightPanelBookDetails(FrontlightPanelBookDetails& details) {
  RenderLock lock(*this);
  if (!txt) return false;

  details.title = txt->getTitle();
  details.author.clear();
  details.chapter.clear();
  if (!initialized || totalPages <= 0) {
    details.progressPercent = 0;
    return true;
  }

  const int page = std::clamp(currentPage, 0, totalPages - 1);
  details.progressPercent = (page + 1) * 100 / totalPages;
  return true;
}

bool TxtReaderActivity::saveProgress(const int page) {
  if (!txt) {
    return false;
  }
  // 6-byte format: page(2 bytes LE) + file offset(4 bytes LE)
  // The offset lets drawCurrentPageToBuffer render without requiring index.bin.
  const size_t offset = (page >= 0 && page < static_cast<int>(pageOffsets.size())) ? pageOffsets[page] : 0;
  uint8_t data[6];
  data[0] = page & 0xFF;
  data[1] = (page >> 8) & 0xFF;
  data[2] = offset & 0xFF;
  data[3] = (offset >> 8) & 0xFF;
  data[4] = (offset >> 16) & 0xFF;
  data[5] = (offset >> 24) & 0xFF;
  if (!writeFileAtomic("TRS", txt->getCachePath() + "/progress.bin", data, sizeof(data))) return false;
  progressSaveDebouncer.markPersisted(static_cast<uint32_t>(page));
  return true;
}

bool TxtReaderActivity::queueProgressSave() {
  if (!progressSaveDebouncer.observe(static_cast<uint32_t>(currentPage))) {
    return true;
  }
  return saveProgress(currentPage);
}

bool TxtReaderActivity::flushQueuedProgress() {
  return !progressSaveDebouncer.hasPending() ||
         saveProgress(static_cast<int>(progressSaveDebouncer.lastObservedPosition()));
}

size_t TxtReaderActivity::loadSavedOffset() const {
  const std::string path = txt->getCachePath() + "/progress.bin";
  recoverAtomicFile(path);
  HalFile f;
  if (!Storage.exists(path.c_str()) || !Storage.openFileForRead("TRS", path, f)) return 0;
  uint8_t data[6];
  const int size = f.read(data, sizeof(data));
  if (size == 6) return data[2] | (data[3] << 8) | (data[4] << 16) | (static_cast<uint32_t>(data[5]) << 24);
  if (size < 4 || pageOffsets.empty()) return 0;
  return pageOffsets[std::min<size_t>(data[0] | (data[1] << 8), pageOffsets.size() - 1)];  // older files: page only
}

bool TxtReaderActivity::loadPageIndexCache() {
  // Cache file format (using serialization module):
  // - uint32_t: magic "TXTI"
  // - uint8_t: cache version
  // - uint32_t: file size (to validate cache)
  // - int32_t: viewport width
  // - int32_t: lines per page
  // - int32_t: font ID (to invalidate cache on font change)
  // - int32_t: vertical and horizontal screen margins (to invalidate cache on margin changes)
  // - uint8_t: paragraph alignment (to invalidate cache on alignment change)
  // - uint32_t: total pages count
  // - N * uint32_t: page offsets

  std::string cachePath = txt->getCachePath() + "/index.bin";
  HalFile f;
  if (!Storage.openFileForRead("TRS", cachePath, f)) {
    LOG_DBG("TRS", "No page index cache found");
    return false;
  }

  // Read and validate header using serialization module
  uint32_t magic;
  serialization::readPod(f, magic);
  if (magic != CACHE_MAGIC) {
    LOG_DBG("TRS", "Cache magic mismatch, rebuilding");
    return false;
  }

  uint8_t version;
  serialization::readPod(f, version);
  if (version != CACHE_VERSION) {
    LOG_DBG("TRS", "Cache version mismatch (%d != %d), rebuilding", version, CACHE_VERSION);
    return false;
  }

  uint32_t fileSize;
  serialization::readPod(f, fileSize);
  if (fileSize != txt->getFileSize()) {
    LOG_DBG("TRS", "Cache file size mismatch, rebuilding");
    return false;
  }

  int32_t cachedWidth;
  serialization::readPod(f, cachedWidth);
  if (cachedWidth != viewportWidth) {
    LOG_DBG("TRS", "Cache viewport width mismatch, rebuilding");
    return false;
  }

  int32_t cachedLines;
  serialization::readPod(f, cachedLines);
  if (cachedLines != linesPerPage) {
    LOG_DBG("TRS", "Cache lines per page mismatch, rebuilding");
    return false;
  }

  int32_t fontId;
  serialization::readPod(f, fontId);
  if (fontId != cachedFontId) {
    LOG_DBG("TRS", "Cache font ID mismatch (%d != %d), rebuilding", fontId, cachedFontId);
    return false;
  }

  int32_t verticalMargin;
  int32_t horizontalMargin;
  serialization::readPod(f, verticalMargin);
  serialization::readPod(f, horizontalMargin);
  if (verticalMargin != cachedVerticalMargin || horizontalMargin != cachedHorizontalMargin) {
    LOG_DBG("TRS", "Cache screen margins mismatch, rebuilding");
    return false;
  }

  uint8_t alignment;
  serialization::readPod(f, alignment);
  if (alignment != cachedParagraphAlignment) {
    LOG_DBG("TRS", "Cache paragraph alignment mismatch, rebuilding");
    return false;
  }

  uint32_t numPages;
  serialization::readPod(f, numPages);
  if (numPages > MAX_CACHE_PAGES) {
    LOG_ERR("TRS", "Cache numPages %u exceeds cap %u, cache invalid", numPages, MAX_CACHE_PAGES);
    f.close();
    return false;
  }

  // Read page offsets
  pageOffsets.clear();
  pageOffsets.reserve(numPages);

  for (uint32_t i = 0; i < numPages; i++) {
    uint32_t offset;
    serialization::readPod(f, offset);
    pageOffsets.push_back(offset);
  }

  totalPages = pageOffsets.size();
  return true;
}

void TxtReaderActivity::savePageIndexCache() const {
  std::string cachePath = txt->getCachePath() + "/index.bin";
  HalFile f;
  if (!Storage.openFileForWrite("TRS", cachePath, f)) {
    LOG_ERR("TRS", "Failed to save page index cache");
    return;
  }

  // Write header using serialization module
  serialization::writePod(f, CACHE_MAGIC);
  serialization::writePod(f, CACHE_VERSION);
  serialization::writePod(f, static_cast<uint32_t>(txt->getFileSize()));
  serialization::writePod(f, static_cast<int32_t>(viewportWidth));
  serialization::writePod(f, static_cast<int32_t>(linesPerPage));
  serialization::writePod(f, static_cast<int32_t>(cachedFontId));
  serialization::writePod(f, static_cast<int32_t>(cachedVerticalMargin));
  serialization::writePod(f, static_cast<int32_t>(cachedHorizontalMargin));
  serialization::writePod(f, cachedParagraphAlignment);
  serialization::writePod(f, static_cast<uint32_t>(pageOffsets.size()));

  // Write page offsets
  for (size_t offset : pageOffsets) {
    serialization::writePod(f, static_cast<uint32_t>(offset));
  }
}

bool TxtReaderActivity::drawCurrentPageToBuffer(const std::string& filePath, GfxRenderer& renderer) {
  Txt txt(filePath, "/.crosspoint");
  if (!txt.load()) {
    LOG_DBG("SLP", "TXT: failed to load %s", filePath.c_str());
    return false;
  }

  // Same orientation and margins as the reader uses.
  ReaderUtils::applyOrientation(renderer, SETTINGS.orientation);
  const PageLayout layout = currentPageLayout(renderer);

  size_t savedOffset = 0;
  FsFile progFile;
  if (Storage.openFileForRead("SLP", txt.getCachePath() + "/progress.bin", progFile)) {
    uint8_t data[6] = {0};
    if (progFile.read(data, 6) == 6) {
      savedOffset = data[2] | (data[3] << 8) | (data[4] << 16) | (static_cast<uint32_t>(data[5]) << 24);
    }
    progFile.close();
  }

  // Load the page lines from file
  std::vector<std::string> pageLines;
  const size_t fileSize = txt.getFileSize();
  size_t offset = savedOffset;
  if (offset >= fileSize) {
    LOG_DBG("SLP", "TXT: page offset out of bounds");
    return false;
  }

  size_t chunkSize = std::min(CHUNK_SIZE, fileSize - offset);
  auto* buffer = static_cast<uint8_t*>(malloc(chunkSize + 1));
  if (!buffer) return false;

  if (!txt.readContent(buffer, offset, chunkSize)) {
    free(buffer);
    return false;
  }
  buffer[chunkSize] = '\0';

  parseAndWrapLines(buffer, chunkSize, offset, fileSize, layout.linesPerPage, renderer, layout.fontId, layout.width,
                    pageLines);
  free(buffer);

  if (pageLines.empty()) return false;

  // Render lines to frame buffer (no displayBuffer call)
  renderer.clearScreen(ReaderUtils::readerBackgroundColor());
  drawLines(renderer, layout, pageLines);
  return true;
}

ScreenshotInfo TxtReaderActivity::getScreenshotInfo() const {
  ScreenshotInfo info;
  info.readerType = ScreenshotInfo::ReaderType::Txt;
  if (txt) {
    const std::string t = txt->getTitle();
    snprintf(info.title, sizeof(info.title), "%s", t.c_str());
  }
  info.currentPage = currentPage + 1;
  info.totalPages = totalPages;
  info.progressPercent = totalPages > 0 ? static_cast<int>((currentPage + 1) * 100.0f / totalPages + 0.5f) : 0;
  if (info.progressPercent > 100) info.progressPercent = 100;
  return info;
}
