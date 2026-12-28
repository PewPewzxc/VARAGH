#include "EpubReaderDrawerActivity.h"

#include <Epub/Page.h>
#include <FontCacheManager.h>
#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <MemoryBudget.h>
#include <SdCardFontSystem.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include "BuiltinBitter.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "DeviceCapabilities.h"
#include "MappedInputManager.h"
#include "ReaderFontLoading.h"
#include "ReaderUtils.h"
#include "SettingsList.h"
#include "StablePageSelectionModel.h"
#include "activities/reader/ControlsOptionsActivity.h"
#include "activities/settings/StatusBarSettingsActivity.h"
#if CROSSINK_SCALABLE_FONTS
#include "activities/settings/TtfRenderOptionsActivity.h"
#endif
#include "components/DrawerHandle.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "components/UIThemeTokens.h"
#include "components/UiAppHelpers.h"
#include "components/icons/keyboardIcons.h"
#include "components/icons/listIcons.h"
#include "components/icons/touchHeaderIcons.h"
#include "fontIds.h"
#include "util/Dictionary.h"
#include "util/DictionaryRegistry.h"
#include "util/ReaderBookProgress.h"

namespace fui = freeink::ui;

namespace {
constexpr int16_t TAB_BAR_HEIGHT = 58;
constexpr int16_t STEP_BUTTON_SIZE = 44;   // the round - and + of the Font & Size page
constexpr int16_t STEP_VALUE_WIDTH = 96;
constexpr int LINE_SPACING_STEP = 5;
constexpr int MARGIN_STEP = 5;
constexpr int BUILTIN_FONTS = CROSSINK_BUILTIN_BITTER ? 2 : 1;  // Lexend Deca, Bitter
constexpr int16_t DRAWER_SIDE_INSET = 16;
constexpr int16_t DRAWER_SCROLLBAR_RIGHT_INSET = 4;
constexpr int16_t DRAWER_LIST_TOP_PADDING = 5;
constexpr int16_t DRAWER_RULE_WIDTH = 3;
constexpr int16_t TAB_BAR_VERTICAL_PADDING = 4;
constexpr int16_t BACK_CARET_VISUAL_INSET = 5;
constexpr int16_t BACK_ICON_VISIBLE_LEFT_INSET = 7;
constexpr int16_t BACK_ICON_SIZE = 32;
constexpr int16_t BACK_CARET_HIT_WIDTH = 64;
constexpr int16_t PANE_TITLE_LEFT = 44;  // the title starts right of the caret, as in Settings
constexpr int LANDSCAPE_ROOT_ROWS = 4;
// Sentinel ACTION_KEYPAD_KEY values for the grid's two non-digit keys; digits use
// their own 0-9 value. Backspace is a separate button (ACTION_KEYPAD_BACKSPACE),
// not a grid key, so it does not need a sentinel here.
constexpr int16_t KEYPAD_DOT = -1;
constexpr int16_t KEYPAD_OK = -2;
constexpr unsigned long PERCENT_KEYPAD_LONG_PRESS_MS = 1000;
constexpr uint8_t PORTRAIT_DRAWER_HEIGHT_PERCENT = 50;
// Non-root landscape panes retain a little more room than portrait. Root
// height is calculated from the rows reserved in drawerHeight().
constexpr uint8_t LANDSCAPE_DRAWER_HEIGHT_PERCENT = 65;
constexpr uint8_t LANDSCAPE_KEYPAD_DRAWER_HEIGHT_PERCENT = 75;

bool isLandscapeOrientation(const GfxRenderer::Orientation orientation) {
  return orientation == GfxRenderer::Orientation::LandscapeClockwise ||
         orientation == GfxRenderer::Orientation::LandscapeCounterClockwise;
}

int16_t readerDrawerHeight(const GfxRenderer& renderer, const ReaderDrawerPane pane) {
  int heightPercent = PORTRAIT_DRAWER_HEIGHT_PERCENT;
  if (isLandscapeOrientation(renderer.getOrientation())) {
    heightPercent = readerDrawerNeedsTallLandscapeSheet(pane) ? LANDSCAPE_KEYPAD_DRAWER_HEIGHT_PERCENT
                                                              : LANDSCAPE_DRAWER_HEIGHT_PERCENT;
  }
  return static_cast<int16_t>(renderer.getScreenHeight() * heightPercent / 100);
}

using Row = ReaderDrawerCatalogItem;
using Draft = ReaderSettingsDraft;
using Change = ReaderSettingsChangeMask;

struct RowInfo {
  Row row;
  StrId name;
  bool opens = false;                                         // arrow at the end of the row
  uint8_t Draft::* toggle = nullptr;                          // a switch for this setting
  EpubReaderMenuAction action = EpubReaderMenuAction::GO_HOME;  // what the reader does; GO_HOME: nothing
  bool reopens = true;                                        // the menu comes back afterwards (always so with buttons)
};

constexpr RowInfo ROWS[] = {
    {Row::HeaderText, StrId::STR_SEC_TEXT},
    {Row::HeaderBook, StrId::STR_SEC_BOOK},
    {Row::HeaderMargins, StrId::STR_SCREEN_MARGIN},
    {Row::HeaderGoTo, StrId::STR_SEC_GO_TO},
    {Row::HeaderReading, StrId::STR_GRP_READING},
    {Row::HeaderShare, StrId::STR_SEC_SHARE},
    {Row::HeaderFont, StrId::STR_FONT_FAMILY},
    {Row::ReaderFont, StrId::STR_FONT_AND_SIZE, true},
    {Row::TtfRendering, StrId::STR_TTF_RENDERING, true},
    {Row::FontSize, StrId::STR_FONT_SIZE_SHORT},
    {Row::LineSpacing, StrId::STR_LINE_SPACING},
    {Row::WordSpacing, StrId::STR_WORD_SPACING},
    {Row::DictionaryFontFamily, StrId::STR_DICTIONARY_FONT},
    {Row::DictionaryFontSize, StrId::STR_DICTIONARY_FONT_SIZE},
    {Row::TextAa, StrId::STR_TEXT_AA, false, &Draft::textAntiAliasing},
    {Row::Focus, StrId::STR_FOCUS_READING, false, &Draft::focusReadingEnabled},
    {Row::GuideDots, StrId::STR_GUIDE_READING, false, &Draft::guideReadingEnabled},
    {Row::PublisherPages, StrId::STR_PUBLISHER_PAGE_NUMBERS, false, &Draft::publisherPageNumbers},
    {Row::EmbeddedStyle, StrId::STR_EMBEDDED_STYLE, false, &Draft::embeddedStyle},
    {Row::Images, StrId::STR_IMAGES},
    {Row::IndexingMethod, StrId::STR_INDEXING_METHOD},
    {Row::Orientation, StrId::STR_ORIENTATION},
    {Row::Alignment, StrId::STR_PARA_ALIGNMENT},
    {Row::Hyphenation, StrId::STR_HYPHENATION, false, &Draft::hyphenationEnabled},
    {Row::ExtraSpacing, StrId::STR_EXTRA_SPACING, false, &Draft::extraParagraphSpacing},
    {Row::ForceIndents, StrId::STR_FORCE_PARAGRAPH_INDENTS, false, &Draft::forceParagraphIndents},
    {Row::MarginVertical, StrId::STR_TOP_BOTTOM},
    {Row::MarginHorizontal, StrId::STR_LEFT_RIGHT},
    {Row::Lookup, StrId::STR_LOOKUP, false, nullptr, EpubReaderMenuAction::LOOKUP, false},
    {Row::LookupHistory, StrId::STR_LOOKUP_HISTORY, true, nullptr, EpubReaderMenuAction::LOOKUP_HISTORY},
    {Row::SelectChapter, StrId::STR_SELECT_CHAPTER, true, nullptr, EpubReaderMenuAction::SELECT_CHAPTER},
    {Row::FindInBook, StrId::STR_FIND_IN_BOOK, true, nullptr, EpubReaderMenuAction::FIND_IN_BOOK},
    {Row::GoToPercent, StrId::STR_GO_TO_PERCENT, true},
    {Row::GoToStablePage, StrId::STR_GO_TO_STABLE_PAGE, true},
    {Row::Footnotes, StrId::STR_FOOTNOTES, true, nullptr, EpubReaderMenuAction::FOOTNOTES, false},
    {Row::PreviousPlace, StrId::STR_PREVIOUS_PLACE, false, nullptr, EpubReaderMenuAction::PREVIOUS_PLACE},
    {Row::ZoomPicture, StrId::STR_ZOOM_PICTURE, false, nullptr, EpubReaderMenuAction::ZOOM_PICTURE},
    {Row::AutoPageTurn, StrId::STR_AUTO_TURN_INTERVAL_SECONDS},
    {Row::ReadingStats, StrId::STR_READING_STATS, true, nullptr, EpubReaderMenuAction::READING_STATS, false},
    {Row::BookmarkToggle, StrId::STR_ADD_BOOKMARK, false, nullptr, EpubReaderMenuAction::BOOKMARK_TOGGLE, false},
    {Row::ViewBookmarks, StrId::STR_VIEW_BOOKMARKS, true, nullptr, EpubReaderMenuAction::VIEW_BOOKMARKS, false},
    {Row::DeleteBookmarks, StrId::STR_DELETE_BOOKMARKS, false, nullptr, EpubReaderMenuAction::DELETE_BOOKMARKS},
    {Row::SaveClipping, StrId::STR_SAVE_CLIPPING, false, nullptr, EpubReaderMenuAction::SAVE_CLIPPING, false},
    {Row::ViewClippings, StrId::STR_VIEW_CLIPPINGS, true, nullptr, EpubReaderMenuAction::VIEW_CLIPPINGS},
    {Row::SyncProgress, StrId::STR_SYNC_PROGRESS, false, nullptr, EpubReaderMenuAction::SYNC, false},
    {Row::NearbyPositionSync, StrId::STR_NEARBY_POSITION_SYNC, false, nullptr,
     EpubReaderMenuAction::NEARBY_POSITION_SYNC, false},
    {Row::SendNearbyBook, StrId::STR_SEND_NEARBY_BOOK, false, nullptr, EpubReaderMenuAction::SEND_NEARBY_BOOK, false},
    {Row::Screenshot, StrId::STR_SCREENSHOT_BUTTON, false, nullptr, EpubReaderMenuAction::SCREENSHOT, false},
    {Row::DisplayQr, StrId::STR_DISPLAY_QR, false, nullptr, EpubReaderMenuAction::DISPLAY_QR},
    {Row::StatusBar, StrId::STR_STATUS_BARS, true},
    {Row::Controls, StrId::STR_CAT_CONTROLS, true},
    {Row::BookDictionary, StrId::STR_BOOK_DICTIONARY},
    {Row::RenderMode, StrId::STR_EPUB_RENDER_MODE},
    {Row::ToggleCompleted, StrId::STR_MARK_FINISHED, false, nullptr, EpubReaderMenuAction::TOGGLE_COMPLETED},
    {Row::TrackBookStats, StrId::STR_TRACK_READING_STATS, false, nullptr,
     EpubReaderMenuAction::TOGGLE_BOOK_STATS_TRACKING},
    {Row::ResetReadingPace, StrId::STR_RESET_READING_PACE, false, nullptr, EpubReaderMenuAction::RESET_READING_PACE,
     false},
    {Row::DeleteCache, StrId::STR_DELETE_CACHE, false, nullptr, EpubReaderMenuAction::DELETE_CACHE},
    {Row::DeleteStats, StrId::STR_DELETE_BOOK_STATS, false, nullptr, EpubReaderMenuAction::DELETE_STATS},
    {Row::ResetBookReaderSettings, StrId::STR_RESET_BOOK_READER_SETTINGS, false, nullptr,
     EpubReaderMenuAction::RESET_BOOK_READER_SETTINGS},
#if CROSSINK_SCALABLE_FONTS
    {Row::TtfReset, StrId::STR_TTF_RESET, true},
#endif
};

constexpr RowInfo NO_ROW{Row::HeaderText, StrId::STR_NONE_OPT};
const RowInfo& rowInfo(const Row row) {
  const auto it = std::find_if(std::begin(ROWS), std::end(ROWS), [row](const RowInfo& info) { return info.row == row; });
  return it == std::end(ROWS) ? NO_ROW : *it;
}

struct ChoiceName {
  StrId name;
  uint8_t value;
};
struct ChoiceRow {
  Row row;
  uint8_t Draft::* setting;
  Change change;
  uint8_t count;
  std::array<ChoiceName, 5> choices;
};

constexpr ChoiceRow CHOICE_ROWS[] = {
    {Row::Orientation,
     &Draft::orientation,
     Change::Orientation,
     4,
     {{{StrId::STR_PORTRAIT, CrossPointSettings::PORTRAIT},
       {StrId::STR_LANDSCAPE_CW, CrossPointSettings::LANDSCAPE_CW},
       {StrId::STR_LANDSCAPE_CCW, CrossPointSettings::LANDSCAPE_CCW},
       {StrId::STR_ORIENTATION_INVERTED, CrossPointSettings::INVERTED}}}},
    {Row::Alignment,
     &Draft::paragraphAlignment,
     Change::Preview | Change::Relayout,
     5,
     {{{StrId::STR_JUSTIFY, 0},
       {StrId::STR_ALIGN_LEFT, 1},
       {StrId::STR_CENTER, 2},
       {StrId::STR_ALIGN_RIGHT, 3},
       {StrId::STR_BOOK_S_STYLE, 4}}}},
    {Row::Images,
     &Draft::imageRendering,
     Change::Relayout,
     3,
     {{{StrId::STR_IMAGES_DISPLAY, 0}, {StrId::STR_IMAGES_PLACEHOLDER, 1}, {StrId::STR_IMAGES_SUPPRESS, 2}}}},
    {Row::RenderMode,
     &Draft::epubRenderMode,
     Change::Relayout,
     3,
     {{{StrId::STR_RENDER_MODE_CROSSINK_DEFAULT, 0},
       {StrId::STR_RENDER_MODE_BALANCED, 1},
       {StrId::STR_RENDER_MODE_LIGHT, 2}}}},
    {Row::IndexingMethod,
     &Draft::indexingMethod,
     Change::Relayout,
     3,
     {{{StrId::STR_INDEXING_INCREMENTAL, 0},
       {StrId::STR_INDEXING_FULL_SECTION, 1},
       {StrId::STR_INDEXING_AUTOMATIC, 2}}}},
};

const ChoiceRow* choiceRow(const Row row) {
  const auto it =
      std::find_if(std::begin(CHOICE_ROWS), std::end(CHOICE_ROWS), [row](const ChoiceRow& c) { return c.row == row; });
  return it == std::end(CHOICE_ROWS) ? nullptr : it;
}

int choiceIndex(const ChoiceRow& row, const uint8_t value) {
  for (int i = 0; i < row.count; ++i) {
    if (row.choices[i].value == value) return i;
  }
  return 0;
}

bool isStepRow(const Row row) {
  return row == Row::FontSize || row == Row::LineSpacing || row == Row::WordSpacing || row == Row::MarginVertical ||
         row == Row::MarginHorizontal;
}

#if CROSSINK_SCALABLE_FONTS
using TtfRow = TtfRenderOptionsActivity::Row;
bool isTtfRow(const Row row) { return row >= Row::TtfHinting && row <= Row::TtfReset; }
// Both lists name the same rows in the same order.
TtfRow ttfRow(const Row row) {
  return static_cast<TtfRow>(static_cast<int>(row) - static_cast<int>(Row::TtfHinting));
}
static_assert(static_cast<int>(Row::TtfReset) - static_cast<int>(Row::TtfHinting) == static_cast<int>(TtfRow::Reset));
#endif

template <size_t MaxInteractions>
void drawButtonSliderStepHints(fui::Screen<MaxInteractions>& screen, const int fineStep, const int coarseStep,
                               const char* unit) {
  fui::TextStyle hint = screen.theme().smallText;
  hint.align = fui::TextAlign::Center;
  const int16_t lineHeight = screen.target().lineHeight(hint.font);
  char line[64];
  std::snprintf(line, sizeof(line), "%s %d%s", tr(STR_STEP_HINT_FRONT), fineStep, unit);
  screen.target().text(screen.takeTop(lineHeight, screen.theme().spaceSm), line, hint);
  std::snprintf(line, sizeof(line), "%s %d%s", tr(STR_STEP_HINT_SIDE), coarseStep, unit);
  screen.target().text(screen.takeTop(lineHeight), line, hint);
}

void setDrawerSelectionStyle(fui::StyleSet& styles) {
  styles = fui::defaultListRowStyles();
  styles.selected.background = fui::Paint::dither(fui::Color::LightGray);
  styles.selected.foreground = fui::Paint::solid(fui::Color::Black);
  styles.selected.radius = 4;
}

fui::Rect drawerScrollbarBounds(fui::Rect bounds) {
  bounds.width = static_cast<int16_t>(bounds.width + DRAWER_SIDE_INSET - DRAWER_SCROLLBAR_RIGHT_INSET);
  return bounds;
}

}  // namespace

EpubReaderDrawerActivity::EpubReaderDrawerActivity(
    GfxRenderer& renderer, MappedInputManager& mappedInput, std::shared_ptr<Epub> epub,
    const EpubReaderPreviewModel* previewModel, const float bookProgressPercent, const uint32_t chapterPage,
    const uint32_t chapterPageCount, const bool chapterPageCountEstimated, const bool hasFootnotes,
    const bool hasDictionary, const bool hasBookmarks, const bool hasClippings, const bool isCurrentPageBookmarked,
    const bool isBookCompleted, const bool showReadingPaceReset, const bool globalStatsEnabled,
    const bool bookStatsEnabled, const uint32_t stableCurrentPage, const uint32_t stablePageCount,
    const uint16_t autoPageTurnIntervalSeconds, const bool automaticPageTurnActive,
    SettingsCallback saveReaderSettingsCallback, void* saveReaderSettingsContext,
    SettingsCallback saveGlobalSettingsCallback, void* saveGlobalSettingsContext,
    SettingsCallback beginGlobalSettingsEditCallback,
    void* beginGlobalSettingsEditContext,
    SettingsCallback endGlobalSettingsEditCallback, void* endGlobalSettingsEditContext,
    const char* dictionaryFontFamilyName, const uint8_t dictionaryFontPointSize, const bool hasDictionaryFontOverride,
    DictionaryFontChangedCallback dictionaryFontChangedCallback,
    void* dictionaryFontChangedContext, const ReaderDrawerState initialState,
    std::unique_ptr<EpubReaderPreviewModel> ownedPreviewModel)
    : Activity("EpubReaderDrawer", renderer, mappedInput),
      epub(std::move(epub)),
      previewModel(previewModel),
      ownedPreviewModel(std::move(ownedPreviewModel)),
      // Round to the nearest whole percent, not the nearest centipercent, so the pane
      // opens on a clean number (e.g. "43.00%") rather than the book's exact fractional
      // position; the keypad is how the user reaches a decimal destination.
      percent(static_cast<int>(std::lround(std::clamp(bookProgressPercent, 0.0f, 100.0f))) * 100),
      stablePage(clampStablePage(stableCurrentPage, stablePageCount)),
      stablePageCount(stablePageCount),
      percentSeed(percent),
      chapterPage(chapterPage),
      chapterPageCount(chapterPageCount),
      chapterPageCountEstimated(chapterPageCountEstimated),
      stablePageSeed(stablePage),
      hasFootnotes(hasFootnotes),
      hasDictionary(hasDictionary),
      hasBookmarks(hasBookmarks),
      hasClippings(hasClippings),
      globalStatsEnabled(globalStatsEnabled),
      bookStatsEnabled(bookStatsEnabled),
      isCurrentPageBookmarked(isCurrentPageBookmarked),
      isBookCompleted(isBookCompleted),
      showReadingPaceReset(showReadingPaceReset),
      automaticPageTurnActive(automaticPageTurnActive),
      autoPageTurnIntervalSeconds(std::clamp(autoPageTurnIntervalSeconds, READER_AUTO_PAGE_TURN_MIN_SECONDS,
                                             READER_AUTO_PAGE_TURN_MAX_SECONDS)),
      state(initialState),
      draft(captureSettings()),
      sourceSettings(draft),
      lastGoodPreviewSettings(draft),
      saveReaderSettingsCallback(saveReaderSettingsCallback),
      saveReaderSettingsContext(saveReaderSettingsContext),
      saveGlobalSettingsCallback(saveGlobalSettingsCallback),
      saveGlobalSettingsContext(saveGlobalSettingsContext),
      beginGlobalSettingsEditCallback(beginGlobalSettingsEditCallback),
      beginGlobalSettingsEditContext(beginGlobalSettingsEditContext),
      endGlobalSettingsEditCallback(endGlobalSettingsEditCallback),
      endGlobalSettingsEditContext(endGlobalSettingsEditContext),
      dictionaryFontPointSize(dictionaryFontPointSize),
      hasDictionaryFontOverride(hasDictionaryFontOverride),
      dictionaryFontChangedCallback(dictionaryFontChangedCallback),
      dictionaryFontChangedContext(dictionaryFontChangedContext),
      uiTarget(makeUiTarget(renderer)),
      app(uiTarget, uiTarget.deviceContext()) {
  if (dictionaryFontFamilyName) {
    std::strncpy(this->dictionaryFontFamilyName, dictionaryFontFamilyName, sizeof(this->dictionaryFontFamilyName) - 1);
  }
  if (!this->previewModel) this->previewModel = this->ownedPreviewModel.get();
  previewUnavailable = !mappedInput.hasTouchHardware() && !this->previewModel;
  // The button menu paints the whole screen, including its sample preview.
  previewDirty = !mappedInput.hasTouchHardware();
}

void EpubReaderDrawerActivity::onEnter() {
  Activity::onEnter();
  if (mappedInput.hasTouchHardware()) mappedInput.setReaderTouchscreenOverride(true);

  const ReaderDrawerCatalog catalog = makeReaderDrawerCatalog(
      {hasFootnotes, hasDictionary, hasBookmarks, hasClippings, showReadingPaceReset, stablePageCount > 0,
       !mappedInput.hasTouchHardware(), globalStatsEnabled, bookStatsEnabled, hasPreviousPlace, hasPicture});
  for (size_t tab = 0; tab < rootRows.size(); ++tab) {
    rootRows[tab].reserve(catalog[tab].count);
    rootRows[tab].assign(catalog[tab].items.begin(), catalog[tab].items.begin() + catalog[tab].count);
  }
  if (!mappedInput.hasTouchHardware()) {
    buttonFocusActive = state.pane != ReaderDrawerPane::Root;
    if (state.pane == ReaderDrawerPane::Root) {
      const auto count = rootRows[static_cast<size_t>(state.tab)].size();
      state.selectedIndex =
          static_cast<int16_t>(std::clamp<int>(state.selectedIndex, 0, std::max(0, static_cast<int>(count) - 1)));
    }
  }
  discoverDictionaries();
  if (state.pane == ReaderDrawerPane::ReaderFont || state.pane == ReaderDrawerPane::TtfRendering) {
    state.pane = ReaderDrawerPane::Root;  // their rows are built on opening
  }
  applySharedUiTheme(app, uiTarget);
  app.on(ACTION_ROW, &EpubReaderDrawerActivity::onRowEvent, this);
  app.on(ACTION_TAB, &EpubReaderDrawerActivity::onTabEvent, this);
  app.on(ACTION_DISMISS, &EpubReaderDrawerActivity::onDismissEvent, this);
  app.on(ACTION_BACK, &EpubReaderDrawerActivity::onBackEvent, this);
  app.on(ACTION_STEP, &EpubReaderDrawerActivity::onStepEvent, this);
  app.on(ACTION_KEYPAD_KEY, &EpubReaderDrawerActivity::onKeypadKeyEvent, this);
  app.on(ACTION_KEYPAD_BACKSPACE, &EpubReaderDrawerActivity::onKeypadBackspaceEvent, this);
  if (app.handlerOverflowed()) {
    LOG_ERR("ERDM", "Touch menu handler table overflowed; a control's action is silently dead");
  }
  app.setScreen(&EpubReaderDrawerActivity::drawerScreen, this);
  requestUpdate();
}

void EpubReaderDrawerActivity::onExit() {
  commitSettings();
  ownedPreviewModel.reset();
  if (!mappedInput.hasTouchHardware()) {
    const auto heap = MemoryBudget::snapshot();
    LOG_DBG("ERDM", "Button preview released: free=%u maxAlloc=%u", heap.freeHeap, heap.maxAllocHeap);
    (void)heap;
  }
  dictionaryRegistry.clear();
  // The reader remains active beneath this drawer. Keep the small catalog for
  // its resident scalable family so reopening Font Size avoids an SD rescan.
#if CROSSINK_SCALABLE_FONTS
  if (!sdFontSystem.hasResidentScalableFamily(SETTINGS.sdFontFamilyName))
#endif
    sdFontSystem.releaseRegistry();
  if (mappedInput.hasTouchHardware()) mappedInput.setReaderTouchscreenOverride(false);
  Activity::onExit();
}

void EpubReaderDrawerActivity::discoverFonts() {
  RenderLock lock;
  GUI.drawPopup(renderer, tr(STR_LOADING_POPUP), true);
  sdFontSystem.refreshIfDirty();
  fontNames = {tr(STR_LEXEND_DECA)};
  if (BUILTIN_FONTS > 1) fontNames.emplace_back(tr(STR_BITTER));
  for (const auto& family : sdFontSystem.registry().getFamilies()) fontNames.push_back(family.name);
}

int EpubReaderDrawerActivity::currentFontIndex() const {
  if (draft.sdFontFamilyName[0] == '\0') return draft.fontFamily < BUILTIN_FONTS ? draft.fontFamily : 0;
  for (size_t i = BUILTIN_FONTS; i < fontNames.size(); ++i) {
    if (fontNames[i] == draft.sdFontFamilyName.data()) return static_cast<int>(i);
  }
  return -1;
}

std::vector<uint8_t> EpubReaderDrawerActivity::fontPointSizes(const char* sdFamily) const {
  if (sdFamily[0] != '\0') {
    if (const auto* family = sdFontSystem.registry().findFamily(sdFamily)) {
      auto sizes = family->availableSizes();
      if (!sizes.empty()) return sizes;
    }
  }
  return {std::begin(BUILTIN_READER_FONT_SIZES), std::end(BUILTIN_READER_FONT_SIZES)};
}

void EpubReaderDrawerActivity::selectFont(const int index) {
  if (index < 0 || index >= static_cast<int>(fontNames.size()) || index == currentFontIndex()) return;
  {
    RenderLock lock;
    if (index < BUILTIN_FONTS) {
      draft.fontFamily = static_cast<uint8_t>(index);
      draft.sdFontFamilyName = {};
    } else {
      std::snprintf(draft.sdFontFamilyName.data(), draft.sdFontFamilyName.size(), "%s", fontNames[index].c_str());
    }
    const auto sizes = fontPointSizes(draft.sdFontFamilyName.data());
    draft.readerFontPointSize = sizes[closestPointSizeIndex(sizes, draft.readerFontPointSize)];
    // The render task loads the draft font when rebuilding its preview.
    fontPreviewLoading = true;
  }
  markSettingChanged(ReaderSettingsChangeMask::Preview | ReaderSettingsChangeMask::Relayout);
  // The TrueType row comes and goes with the font.
  auto rows = rowsFor(ReaderDrawerPane::ReaderFont);
  {
    RenderLock lock;
    const auto shift = static_cast<int16_t>(rows.size() - paneRows.size());
    state.selectedIndex += shift;
    if (state.paneTopIndex > 0) state.paneTopIndex += shift;
    paneRows = std::move(rows);
  }
  requestUpdate();
}

#if CROSSINK_SCALABLE_FONTS
void EpubReaderDrawerActivity::saveTtfRenderingProfile() {
  const char* const family = draft.sdFontFamilyName.data();
  if (ttfRenderProfile == TTF_RENDER_PROFILES.profileFor(family)) return;
  if (!TTF_RENDER_PROFILES.setProfile(family, ttfRenderProfile)) {
    LOG_ERR("ERDM", "Failed to save TTF rendering profile for %s", family);
    return;
  }
  ttfRenderingChanged = ttfRenderProfile != initialTtfRenderProfile;
}

void EpubReaderDrawerActivity::finishTtfRenderingEdit() {
  if (!ttfRenderingChanged) return;
  if (sdFontSystem.reloadActiveScalableFamily(renderer, draft.sdFontFamilyName.data())) {
    previewFontMetricsChanged = true;
    markSettingChanged(ReaderSettingsChangeMask::Preview | ReaderSettingsChangeMask::Relayout);
  }
  ttfRenderingChanged = false;
}

void EpubReaderDrawerActivity::showTtfRenderingOptions(const RowId row) {
  const auto options = TtfRenderOptionsActivity::optionLabels(ttfRow(row));
  showSheet(TtfRenderOptionsActivity::titleId(ttfRow(row)), std::vector<std::string>(options.begin(), options.end()),
            TtfRenderOptionsActivity::selectedOption(ttfRenderProfile, ttfRow(row)), [this, row](const int index) {
              TtfRenderOptionsActivity::setOption(ttfRenderProfile, ttfRow(row), index);
              if (row == RowId::TtfHinting) openPane(ReaderDrawerPane::TtfRendering);  // its rows depend on it
              saveTtfRenderingProfile();
            });
}
#endif

void EpubReaderDrawerActivity::discoverDictionaries() {
  dictionaryRegistry.discover();
  dictionaryLabels.clear();
  dictionaryPaths.clear();
  dictionaryLabels.reserve(dictionaryRegistry.getEntries().size() + 1);
  dictionaryPaths.reserve(dictionaryRegistry.getEntries().size() + 1);
  dictionaryLabels.emplace_back(tr(STR_DICT_USE_GLOBAL));
  dictionaryPaths.emplace_back();
  for (const auto& entry : dictionaryRegistry.getEntries()) {
    dictionaryLabels.push_back(entry.name);
    dictionaryPaths.push_back(entry.basePath);
  }
  bookDictionaryPath = epub ? Dictionary::readDictPath(epub->getCachePath().c_str()) : std::string{};
}

void EpubReaderDrawerActivity::commitSettings() {
  if (!settingsChanged) return;
  if (!mappedInput.hasTouchHardware() && draft.sdFontFamilyName[0] != '\0' &&
      (draft.sdFontFamilyName != lastGoodPreviewSettings.sdFontFamilyName ||
       draft.readerFontPointSize != lastGoodPreviewSettings.readerFontPointSize)) {
    // A queued preview may not have rendered before Back or an external exit.
    // Save only an SD font whose preview already loaded and prewarmed.
    LOG_ERR("ERDM", "Selected SD font was not previewed; retaining previous reader font");
    restoreReaderDraftFont(draft, lastGoodPreviewSettings);
  }
  applySettings(draft);
  if (saveReaderSettingsCallback) {
    saveReaderSettingsCallback(saveReaderSettingsContext);
  } else if (!SETTINGS.saveToFile()) {
    LOG_ERR("ERDM", "Failed to persist touch reader settings");
  }
  settingsChanged = false;
}

ReaderSettingsDraft EpubReaderDrawerActivity::captureSettings() {
  ReaderSettingsDraft value;
  value.fontFamily = SETTINGS.fontFamily;
  value.readerFontPointSize = SETTINGS.readerFontPointSize;
  std::strncpy(value.sdFontFamilyName.data(), SETTINGS.sdFontFamilyName, value.sdFontFamilyName.size() - 1);
  value.lineHeightPercent = SETTINGS.lineHeightPercent;
  value.wordSpacing = SETTINGS.wordSpacing;
  value.screenMarginVertical = SETTINGS.screenMarginVertical;
  value.screenMarginHorizontal = SETTINGS.screenMarginHorizontal;
  value.orientation = SETTINGS.orientation;
  value.paragraphAlignment = SETTINGS.paragraphAlignment;
  value.textAntiAliasing = SETTINGS.textAntiAliasing;
  value.focusReadingEnabled = SETTINGS.focusReadingEnabled;
  value.guideReadingEnabled = SETTINGS.guideReadingEnabled;
  value.hyphenationEnabled = SETTINGS.hyphenationEnabled;
  value.publisherPageNumbers = SETTINGS.publisherPageNumbers;
  value.extraParagraphSpacing = SETTINGS.extraParagraphSpacing;
  value.forceParagraphIndents = SETTINGS.forceParagraphIndents;
  value.embeddedStyle = SETTINGS.embeddedStyle;
  value.imageRendering = SETTINGS.imageRendering;
  value.epubRenderMode = SETTINGS.epubRenderMode;
  value.indexingMethod = SETTINGS.indexingMethod;
  return value;
}

void EpubReaderDrawerActivity::applySettings(const ReaderSettingsDraft& value) {
  SETTINGS.fontFamily = value.fontFamily;
  SETTINGS.readerFontPointSize = value.readerFontPointSize;
  std::strncpy(SETTINGS.sdFontFamilyName, value.sdFontFamilyName.data(), sizeof(SETTINGS.sdFontFamilyName) - 1);
  SETTINGS.sdFontFamilyName[sizeof(SETTINGS.sdFontFamilyName) - 1] = '\0';
  SETTINGS.lineHeightPercent = value.lineHeightPercent;
  SETTINGS.wordSpacing = value.wordSpacing;
  SETTINGS.screenMarginVertical = value.screenMarginVertical;
  SETTINGS.screenMarginHorizontal = value.screenMarginHorizontal;
  SETTINGS.orientation = value.orientation;
  SETTINGS.paragraphAlignment = value.paragraphAlignment;
  SETTINGS.textAntiAliasing = value.textAntiAliasing;
  SETTINGS.focusReadingEnabled = value.focusReadingEnabled;
  SETTINGS.guideReadingEnabled = value.guideReadingEnabled;
  SETTINGS.hyphenationEnabled = value.hyphenationEnabled;
  SETTINGS.publisherPageNumbers = value.publisherPageNumbers;
  SETTINGS.extraParagraphSpacing = value.extraParagraphSpacing;
  SETTINGS.forceParagraphIndents = value.forceParagraphIndents;
  SETTINGS.embeddedStyle = value.embeddedStyle;
  SETTINGS.imageRendering = value.imageRendering;
  SETTINGS.epubRenderMode = value.epubRenderMode;
  SETTINGS.indexingMethod = value.indexingMethod;
}

void EpubReaderDrawerActivity::markSettingChanged(const ReaderSettingsChangeMask mask) {
  settingsChanged = true;
  didChangeSettings = true;
  previewDirty = previewDirty || hasReaderSettingsChange(mask, ReaderSettingsChangeMask::Preview);
  changeMask = changeMask | mask;
}

void EpubReaderDrawerActivity::closeAndReturn(const bool cancelled, const EpubReaderMenuAction action,
                                              const bool reopenDrawer) {
#if CROSSINK_SCALABLE_FONTS
  // ActivityManager copies the result before onExit(). Resolve a pending TTF
  // edit here so the reader knows its old font ID and section need replacing.
  finishTtfRenderingEdit();
#endif
  const bool changed = didChangeSettings;
  commitSettings();
  ownedPreviewModel.reset();
  if (!mappedInput.hasTouchHardware()) previewModel = nullptr;
  MenuResult menu{cancelled ? -1 : static_cast<int>(action), draft.orientation, changed};
  menu.drawerState = state;
  menu.changeMask = changeMask;
  menu.reopenDrawer = !cancelled && reopenDrawer;
  ActivityResult result;
  result.isCancelled = cancelled;
  result.data = menu;
  setResult(std::move(result));
  finish();
}

bool EpubReaderDrawerActivity::handleHomeGesture() {
  if (optionPopup.isActive()) {
    optionPopup.dismiss(mappedInput, [this] { requestUpdate(); });
  } else {
    closePane();
  }
  return true;
}

void EpubReaderDrawerActivity::onRowEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<EpubReaderDrawerActivity*>(user);
  self->buttonFocusActive = false;
  self->state.selectedIndex = event.value;
  self->app.clearTapFlash();
  self->activateListIndex(event.value);
}

void EpubReaderDrawerActivity::onTabEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<EpubReaderDrawerActivity*>(user);
  if (event.value < 0 || event.value >= static_cast<int16_t>(READER_DRAWER_TAB_COUNT)) return;
  self->buttonFocusActive = false;
  self->app.clearTapFlash();
  self->changeTab(static_cast<ReaderDrawerTab>(event.value));
}

void EpubReaderDrawerActivity::onDismissEvent(const fui::ActionEvent&, void* user) {
  static_cast<EpubReaderDrawerActivity*>(user)->closeAndReturn(true);
}

void EpubReaderDrawerActivity::onBackEvent(const fui::ActionEvent&, void* user) {
  auto* self = static_cast<EpubReaderDrawerActivity*>(user);
  self->buttonFocusActive = false;
  self->closePane();
}

// value: row index * 2, plus 1 for the + button.
void EpubReaderDrawerActivity::onStepEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<EpubReaderDrawerActivity*>(user);
  self->buttonFocusActive = false;
  self->app.clearTapFlash();
  const auto& rows = self->activeRows();
  const int index = event.value / 2;
  if (event.value < 0 || index >= static_cast<int>(rows.size())) return;
  self->state.selectedIndex = static_cast<int16_t>(index);
  self->stepRow(rows[index], event.value % 2 != 0 ? 1 : -1);
  self->requestUpdate();
}

void EpubReaderDrawerActivity::drawerScreen(UiApp::ScreenType& screen, void* user) {
  static_cast<EpubReaderDrawerActivity*>(user)->buildDrawer(screen);
}

int16_t EpubReaderDrawerActivity::drawerHeight() const {
  if (CROSSINK_APP_READER_SAMPLE_PREVIEW) return renderer.getScreenHeight();
  fui::SheetProps sheet;
  sheet.ruleWidth = DRAWER_RULE_WIDTH;
  const int16_t grabberBand = DrawerHandle::bandHeight(sheet);
  // Size landscape root menus from their real row cadence so the tab chrome
  // and grabber do not consume one of the intended visible rows.
  const int16_t tabBarHeight = static_cast<int16_t>(TAB_BAR_HEIGHT + TAB_BAR_VERTICAL_PADDING * 2);
  int16_t drawerHeight = static_cast<int16_t>(readerDrawerHeight(renderer, state.pane) + grabberBand);
  if (state.pane == ReaderDrawerPane::Root && isLandscapeOrientation(renderer.getOrientation())) {
    const int16_t rowHeight = app.theme().rowHeight;
    const int16_t gap = app.theme().spaceSm;
    drawerHeight = static_cast<int16_t>(grabberBand + sheet.ruleWidth + tabBarHeight + DRAWER_LIST_TOP_PADDING +
                                        readerDrawerListHeightForRows(LANDSCAPE_ROOT_ROWS, rowHeight, gap));
    drawerHeight = std::min<int16_t>(drawerHeight, renderer.getScreenHeight());
  }
  return drawerHeight;
}

fui::Rect EpubReaderDrawerActivity::previewBounds() const {
  if (CROSSINK_APP_READER_SAMPLE_PREVIEW) return samplePreviewBounds;
  const int16_t height = static_cast<int16_t>(renderer.getScreenHeight() - drawerHeight());
  return fui::Rect{0, 0, renderer.getScreenWidth(), height};
}

bool EpubReaderDrawerActivity::showsSamplePreview() const {
  if (!CROSSINK_APP_READER_SAMPLE_PREVIEW) return false;
  return readerDrawerShowsSamplePreview(state.pane, state.tab);
}

void EpubReaderDrawerActivity::buildDrawer(UiApp::ScreenType& screen) {
  fui::SheetProps sheet;
  const bool buttonDevice = !mappedInput.hasTouchHardware();
  sheet.anchor = fui::SheetEdge::Bottom;
  sheet.dismissAction = ACTION_DISMISS;
  sheet.radius = 0;
  sheet.ruleWidth = DRAWER_RULE_WIDTH;
  const int16_t tabBarHeight = static_cast<int16_t>(TAB_BAR_HEIGHT + TAB_BAR_VERTICAL_PADDING * 2);
  if (CROSSINK_APP_READER_SAMPLE_PREVIEW) {
    screen.target().fill(screen.device().screen(), fui::Paint::solid(fui::Color::White));
    const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
    screen.setContentMarginFromScreen(fui::Insets{
        static_cast<int16_t>(safe.y), static_cast<int16_t>(renderer.getScreenWidth() - safe.x - safe.width),
        static_cast<int16_t>(renderer.getScreenHeight() - safe.y - safe.height), static_cast<int16_t>(safe.x)});
    drawerHandleRect = {};
  } else {
    const fui::Rect sheetContent = screen.sheet(sheet, drawerHeight());
    drawerHandleRect = DrawerHandle::registerTap(screen.frame(), sheetContent, sheet, ACTION_DISMISS);
  }
  int16_t buttonHeaderHeight = 0;
  if (buttonDevice) {
    const auto& metrics = UITheme::getInstance().getMetrics();
    buttonHeaderHeight = static_cast<int16_t>(metrics.topPadding + TouchHeaderBackButton::height(metrics, mappedInput) +
                                              metrics.tabBarHeight);
    screen.takeTop(buttonHeaderHeight);
  }
  // Give every tab row four pixels of white space above and below its icons.
  // The tab pill keeps its previous size so the selected background does not
  // become taller with the row.
  const fui::Rect tabs = buttonDevice ? screen.takeTop(tabBarHeight) : screen.takeBottom(tabBarHeight);
  buildTabBar(screen, tabs, buttonDevice);
  samplePreviewBounds = {};
#if CROSSINK_APP_READER_SAMPLE_PREVIEW
  if (showsSamplePreview()) {
    const auto& metrics = UITheme::getInstance().getMetrics();
    // In portrait, keep the sample at its pre-header height so the new book
    // progress row does not remove a line. Landscape needs room for its rows.
    const int previewBaseHeight =
        screen.body().height + (isLandscapeOrientation(renderer.getOrientation()) ? 0 : buttonHeaderHeight);
    const int previewHeight = previewBaseHeight * metrics.previewHeightPercent / 100;
    samplePreviewBounds =
        screen.takeTop(static_cast<int16_t>(previewHeight), static_cast<int16_t>(metrics.verticalSpacing));
  }
#endif
  screen.insetContent(fui::Insets{sheet.ruleWidth, DRAWER_SIDE_INSET, 0, DRAWER_SIDE_INSET});

  switch (state.pane) {
    case ReaderDrawerPane::Percent:
      buildPercentPane(screen);
      break;
    case ReaderDrawerPane::StablePage:
      buildStablePagePane(screen);
      break;
    default:
      buildRows(screen);
      break;
  }
}

void EpubReaderDrawerActivity::drawButtonBookHeader() {
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect header{safe.x, safe.y + metrics.topPadding, safe.width,
                    TouchHeaderBackButton::height(metrics, mappedInput)};
  GUI.drawHeader(renderer, header, epub ? epub->getTitle().c_str() : "", nullptr, false, true);

  const Rect summary{safe.x, header.y + header.height, safe.width, metrics.tabBarHeight};
  char progress[96];
  formatReaderBookProgress(progress, sizeof(progress), chapterPage, chapterPageCount, chapterPageCountEstimated,
                           percentSeed / 100);
  GUI.drawSubHeader(renderer, summary, progress);
  renderer.drawLine(summary.x, summary.y + summary.height - 1, summary.x + summary.width - 1,
                    summary.y + summary.height - 1, 1, true);
}

void EpubReaderDrawerActivity::buildTabBar(UiApp::ScreenType& screen, const fui::Rect rect, const bool drawBottomRule) {
  const std::array<fui::BitmapRef, READER_DRAWER_TAB_COUNT> icons = {
      fui::bitmapFromIcon(icon_case_sensitive_32), fui::bitmapFromIcon(icon_text_align_start_24),
      fui::bitmapFromIcon(icon_ellipsis_24), fui::bitmapFromIcon(icon_bookmark_24), fui::bitmapFromIcon(icon_cog_24)};
  std::array<fui::TabItem, READER_DRAWER_TAB_COUNT> tabs{};
  for (size_t i = 0; i < tabs.size(); ++i) {
    tabs[i].icon = icons[i];
    tabs[i].value = static_cast<int16_t>(i);
    tabs[i].selected = static_cast<size_t>(state.tab) == i;
  }
  fui::TabBarProps props;
  props.tabs = tabs.data();
  props.count = static_cast<uint8_t>(tabs.size());
  props.action = ACTION_TAB;
  props.inputMask = fui::InputTouch;
  props.tabStyles = fui::plainStyles();
  props.tabStyles.selected.background = fui::Paint::solid(fui::Color::Black);
  props.tabStyles.selected.foreground = fui::Paint::solid(fui::Color::White);
  props.tabStyles.selected.radius = 4;
  if (!mappedInput.hasTouchHardware() && (state.pane != ReaderDrawerPane::Root || buttonFocusActive)) {
    props.tabStyles.selected.background = fui::Paint::solid(fui::Color::White);
    props.tabStyles.selected.foreground = fui::Paint::solid(fui::Color::Black);
    props.tabStyles.selected.border = fui::Paint::solid(fui::Color::Black);
    props.tabStyles.selected.borderWidth = 1;
  }
  props.tabInset = fui::Insets{static_cast<int16_t>(4 + TAB_BAR_VERTICAL_PADDING), 4,
                               static_cast<int16_t>(8 + TAB_BAR_VERTICAL_PADDING), 4};
  const int16_t ruleY = drawBottomRule ? static_cast<int16_t>(rect.bottom() - 1) : rect.y;
  screen.target().fill(fui::Rect{rect.x, ruleY, rect.width, 1}, fui::Paint::solid(fui::Color::Black));
  fui::tabBar(screen.frame(), rect, props);
}

void EpubReaderDrawerActivity::buildPaneHeader(UiApp::ScreenType& screen) {
  fui::HeaderProps header;
  header.title = paneTitle();
  header.centered = false;
  header.borderEdges = fui::EdgesNone;
  header.styles = fui::plainStyles();
  header.titleText = screen.theme().titleText;
  header.titleText.bold = true;
  header.sidePadding = PANE_TITLE_LEFT;
  header.minTouchSize = screen.theme().minTouchSize;
  const fui::Rect rect = screen.takeTop(screen.theme().headerHeight);
  fui::header(screen.frame(), rect, header);

  fui::ButtonProps back;
  back.icon = fui::bitmapFromIcon(icon_back_32);
  back.action = ACTION_BACK;
  back.styles = fui::plainStyles();
  back.minTouchSize = screen.theme().minTouchSize;
  const int16_t buttonSize = static_cast<int16_t>(rect.height - 8);
  // The caret stays at the left edge, but reserve a wide header-only tap band
  // to its right. It does not grow vertically into the pane's first control.
  back.hitPadding.right = std::max<int16_t>(0, static_cast<int16_t>(BACK_CARET_HIT_WIDTH - buttonSize));
  const int16_t centeredIconInset = std::max<int16_t>(0, static_cast<int16_t>((buttonSize - 8 - BACK_ICON_SIZE) / 2));
  const int16_t leadingInset =
      static_cast<int16_t>(BACK_CARET_VISUAL_INSET - 4 - centeredIconInset - BACK_ICON_VISIBLE_LEFT_INSET);
  fui::button(
      screen.frame(),
      fui::Rect{static_cast<int16_t>(rect.x + leadingInset), static_cast<int16_t>(rect.y + 4), buttonSize, buttonSize},
      back);
}

const std::vector<EpubReaderDrawerActivity::RowId>& EpubReaderDrawerActivity::activeRows() const {
  return state.pane == ReaderDrawerPane::Root ? rootRows[static_cast<size_t>(state.tab)] : paneRows;
}

void EpubReaderDrawerActivity::buildRows(UiApp::ScreenType& screen) {
  if (state.pane == ReaderDrawerPane::Root) {
    screen.spacer(DRAWER_LIST_TOP_PADDING);
  } else {
    buildPaneHeader(screen);
  }
  const auto& rows = activeRows();
  const auto& theme = screen.theme();
  const fui::Rect listBounds = screen.body();
  const bool buttonDevice = !mappedInput.hasTouchHardware();
  const int16_t rowHeight = buttonDevice ? uiListRowHeight(theme, UiListRowType::SingleLine) : theme.rowHeight;
  const int16_t gap =
      buttonDevice ? static_cast<int16_t>(theme.spaceMd * rowHeight / theme.rowHeight) : theme.spaceSm;
  const int16_t headingLine = screen.target().lineHeight(theme.smallText.font);
  const int16_t headingHeight = static_cast<int16_t>(headingLine + 12);

  int16_t& storedTop =
      state.pane == ReaderDrawerPane::Root ? state.rootTopIndex[static_cast<size_t>(state.tab)] : state.paneTopIndex;
  const int total = static_cast<int>(rows.size());
  const auto window = readerDrawerRowWindow(
      total, listBounds.height, gap, storedTop, buttonFocusActive ? state.selectedIndex : -1,
      [&](const int i) { return isReaderDrawerHeader(rows[i]) ? headingHeight : rowHeight; });
  storedTop = static_cast<int16_t>(window.top);
  visibleRows = std::max(1, window.count);

  for (int i = window.top; i < window.top + window.count; ++i) {
    const RowId row = rows[i];
    const bool heading = isReaderDrawerHeader(row);
    const fui::Rect rect = screen.takeTop(heading ? headingHeight : rowHeight, gap);
    if (heading) {
      const int16_t side = fui::SettingRowProps{}.sidePadding;
      const fui::Rect text{static_cast<int16_t>(rect.x + side), static_cast<int16_t>(rect.bottom() - headingLine - 4),
                           static_cast<int16_t>(rect.width - side * 2), headingLine};
      screen.target().text(text, rowLabel(row, i), theme.smallText);
      screen.target().fill(fui::Rect{text.x, static_cast<int16_t>(rect.bottom() - 1), text.width, 1},
                           fui::Paint::solid(fui::Color::Black));
      continue;
    }
    char value[48] = {};
    fui::SettingRowProps props;
    props.label = rowLabel(row, i);
    props.value = rowValue(row, value, sizeof(value));
    // A long dictionary or font name must leave room for the row's own name.
    const std::string shortValue =
        props.value ? renderer.truncatedText(uiScaleSpec().bodyFontId, props.value, rect.width / 2) : std::string();
    if (props.value) props.value = shortValue.c_str();
    props.action = ACTION_ROW;
    props.valueId = static_cast<int16_t>(i);
    props.drawChevron = rowInfo(row).opens;
    props.drawPicker = !props.drawChevron && props.value != nullptr;
    props.labelText = theme.bodyText;
    props.labelText.maxLines = 2;
    props.valueText = theme.bodyText;
    if (buttonDevice) props.minTouchSize = rowHeight;
    setDrawerSelectionStyle(props.styles);
    const bool focused = isReaderDrawerRowFocused(buttonFocusActive, state.selectedIndex, static_cast<int16_t>(i));
    props.state = focused ? fui::StateSelected : fui::StateNormal;
    if (isStepRow(row)) {
      buildStepRow(screen, rect, props, focused);
    } else if (rowIsToggle(row)) {
      fui::ToggleRowProps toggle;
      toggle.row = props;
      toggle.checked = rowToggleValue(row);
      toggle.toggleAction = ACTION_ROW;
      toggle.toggleValue = static_cast<int16_t>(i);
      fui::toggleRow(screen.frame(), rect, toggle);
    } else {
      const bool currentFont = row == RowId::FontChoice && i - firstFontRow() == currentFontIndex();
      props.labelText.bold = props.labelText.bold || currentFont;
      fui::settingRow(screen.frame(), rect, props);
      if (currentFont) {
        // The tick of the option sheets and of Settings > Font & Size.
        const int right = rect.right() - props.sidePadding;
        const int cy = rect.y + rect.height / 2;
        renderer.drawLine(right - 22, cy, right - 15, cy + 7, 3, true);
        renderer.drawLine(right - 15, cy + 7, right - 1, cy - 8, 3, true);
      }
    }
  }
  fui::drawListScrollIndicator(screen.target(), drawerScrollbarBounds(listBounds), total, visibleRows, window.top,
                               theme.listScrollWidth, theme.listScrollSide, theme.listScrollInset);
}

// [Label   (-) value (+)]. While buttons change the value, both circles are black.
void EpubReaderDrawerActivity::buildStepRow(UiApp::ScreenType& screen, const fui::Rect rect, fui::SettingRowProps row,
                                            const bool focused) {
  const bool editing = focused && stepEditing;
  if (focused && fui::focusRowsVisible()) {
    screen.target().fill(rect, fui::Paint::dither(fui::Color::LightGray), 4);
  }
  fui::StepperRowProps step;
  step.decrement = step.increment = ACTION_STEP;
  step.decrementValue = static_cast<int16_t>(row.valueId * 2);
  step.incrementValue = static_cast<int16_t>(row.valueId * 2 + 1);
  step.value = row.value;
  row.action = fui::NO_ACTION;
  row.drawPicker = false;  // the two circles already say how to change it
  row.valueText.bold = true;
  step.row = row;
  step.buttonWidth = step.buttonHeight = std::min<int16_t>(STEP_BUTTON_SIZE, static_cast<int16_t>(rect.height - 4));
  step.buttonRadius = static_cast<uint8_t>(step.buttonWidth / 2);
  step.valueWidth = STEP_VALUE_WIDTH;
  step.gap = 0;
  step.buttonStyles = fui::plainStyles();
  step.buttonStyles.normal.border = fui::Paint::solid(fui::Color::Black);
  step.buttonStyles.normal.borderWidth = 2;
  step.buttonStyles.normal.background = fui::Paint::solid(editing ? fui::Color::Black : fui::Color::White);
  step.controlPaint = fui::Paint::solid(editing ? fui::Color::White : fui::Color::Black);
  fui::stepperRow(screen.frame(), rect, step);
}

void EpubReaderDrawerActivity::buildPercentPane(UiApp::ScreenType& screen) {
  buildPaneHeader(screen);
  if (!mappedInput.hasTouchHardware() && !percentKeypadActive) {
    buildPercentSlider(screen);
    return;
  }
  char value[16];
  // Nothing typed yet: show the actual value the OK key would use (the position the
  // pane opened with), not a placeholder that would misrepresent what confirming does.
  if (entryLen > 0) {
    std::snprintf(value, sizeof(value), "%s%%", entryText);
  } else if (percentKeypadActive) {
    std::snprintf(value, sizeof(value), "0%%");
  } else {
    std::snprintf(value, sizeof(value), "%d.%02d%%", percent / 100, percent % 100);
  }
  // A keypad opened on a button device shows "0%" until a digit is typed, so it
  // has no destination to describe yet.
  buildDrawerKeypad(screen, /*allowDecimal=*/true, value, /*showLanding=*/!(percentKeypadActive && entryLen == 0));
}

void EpubReaderDrawerActivity::buildPercentLanding(UiApp::ScreenType& screen) {
  if (!landingProvider) return;
  PercentLanding landing;
  if (!landingProvider(static_cast<float>(percent) / 100.0f, landing)) return;
  const auto& theme = screen.theme();
  fui::TextStyle style = theme.smallText;
  style.align = fui::TextAlign::Center;
  const int16_t lineHeight = screen.target().lineHeight(style.font);
  const fui::Insets sideInset{0, theme.spaceLg, 0, theme.spaceLg};
  if (!landing.chapter.empty()) {
    fui::TextStyle title = style;
    title.bold = true;
    screen.target().text(screen.takeTop(lineHeight, theme.spaceSm).inset(sideInset), landing.chapter.c_str(), title);
  }
  if (landing.page > 0 && landing.pageCount > 0) {
    char line[48];
    std::snprintf(line, sizeof(line), landing.estimated ? tr(STR_LANDING_PAGE_ESTIMATE) : tr(STR_LANDING_PAGE),
                  static_cast<unsigned>(landing.page), static_cast<unsigned>(landing.pageCount));
    screen.target().text(screen.takeTop(lineHeight, theme.spaceSm).inset(sideInset), line, style);
  }
}

void EpubReaderDrawerActivity::buildPercentSlider(UiApp::ScreenType& screen) {
  const auto& theme = screen.theme();
  fui::TextStyle readout = theme.titleText;
  readout.align = fui::TextAlign::Center;
  const int16_t readoutHeight = screen.target().lineHeight(readout.font);
  const int16_t hintHeight = screen.target().lineHeight(theme.smallText.font);
  const int16_t groupHeight =
      static_cast<int16_t>(readoutHeight + theme.rowHeight + hintHeight * 3 + theme.spaceLg * 2 + theme.spaceSm * 2);
  screen.spacer(std::max<int16_t>(0, static_cast<int16_t>((screen.body().height - groupHeight) / 2)));

  char value[16];
  std::snprintf(value, sizeof(value), "%d.%02d%%", percent / 100, percent % 100);
  screen.target().text(screen.takeTop(readoutHeight, theme.spaceLg), value, readout);
  buildPercentLanding(screen);

  // The slider is visual only on button devices. Physical buttons change the
  // value directly, preserving the old selector's 1% and 10% steps.
  const fui::Insets sideInset{0, static_cast<int16_t>(theme.spaceLg * 2), 0, static_cast<int16_t>(theme.spaceLg * 2)};
  const fui::Rect row = screen.takeTop(theme.rowHeight, theme.spaceLg).inset(sideInset);
  fui::SliderProps slider;
  slider.value = percent / 10;
  slider.max = 1000;
  fui::slider(screen.frame(), row, slider);

  drawButtonSliderStepHints(screen, 1, 10, "%");
  screen.spacer(theme.spaceSm);
  char keyboardHint[64];
  std::snprintf(keyboardHint, sizeof(keyboardHint), I18N.get(StrId::STR_HOLD_FOR_KEYBOARD), tr(STR_SELECT));
  fui::TextStyle hint = theme.smallText;
  hint.align = fui::TextAlign::Center;
  screen.target().text(screen.takeTop(hintHeight), keyboardHint, hint);
}

void EpubReaderDrawerActivity::buildStablePagePane(UiApp::ScreenType& screen) {
  buildPaneHeader(screen);
  char value[32];
  if (entryLen > 0) {
    std::snprintf(value, sizeof(value), "%s / %lu", entryText, static_cast<unsigned long>(stablePageCount));
  } else {
    std::snprintf(value, sizeof(value), "%lu / %lu", static_cast<unsigned long>(stablePage),
                  static_cast<unsigned long>(stablePageCount));
  }
  buildDrawerKeypad(screen, /*allowDecimal=*/false, value);
}

// Shared by the Percent and StablePage panes: a live readout with a backspace icon,
// and a 4x3 grid (1-9 / 0, ., OK). There is no separate Confirm button here (unlike
// every other pane) - the drawer sheet's height budget only has room for the grid
// itself once the header and readout are accounted for, so OK lives in the grid
// instead, matching EpubReaderPercentSelectionActivity's non-touch keypad. The
// button device moves focus through the grid and uses Confirm on the selected key.
void EpubReaderDrawerActivity::buildDrawerKeypad(UiApp::ScreenType& screen, const bool allowDecimal,
                                                 const char* value, const bool showLanding) {
  const auto& theme = screen.theme();
  fui::TextStyle readout = theme.titleText;
  readout.align = fui::TextAlign::Center;
  const int16_t readoutLh = screen.target().lineHeight(readout.font);
  const int16_t readoutRowH = std::max<int16_t>(theme.rowHeight, static_cast<int16_t>(readoutLh + 16));
  const fui::Rect readoutRow = screen.takeTop(readoutRowH, theme.spaceLg);
  const int16_t iconSize = readoutRow.height;
  const fui::Rect iconRect{static_cast<int16_t>(readoutRow.right() - iconSize), readoutRow.y, iconSize,
                           readoutRow.height};
  // The icon sits in unused space at the row's edge; keep the readout centered
  // in the full row instead of shifting it left when the icon appears.
  screen.target().text(readoutRow, value, readout);

  if (entryLen > 0 || !mappedInput.hasTouchHardware()) {
    fui::ButtonProps backspaceBtn;
    backspaceBtn.icon = fui::bitmapFromIcon(icon_backspace_28);
    backspaceBtn.action = ACTION_KEYPAD_BACKSPACE;
    backspaceBtn.inputMask = mappedInput.hasTouchHardware() ? fui::InputTouch : fui::InputNone;
    backspaceBtn.state = keypadBackspaceFocused ? fui::StateSelected : fui::StateNormal;
    backspaceBtn.enabled = entryLen > 0;
    screen.button(backspaceBtn, iconRect);
  }
  if (showLanding) buildPercentLanding(screen);

  fui::Rect gridArea = screen.body().inset(fui::Insets{0, theme.spaceLg, theme.spaceLg, theme.spaceLg});
  gridArea.height = std::max<int16_t>(0, gridArea.height);

  static const char* const kDigitLabels[10] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
  for (int i = 0; i < 9; ++i) {
    keypadKeys[static_cast<size_t>(i)].label = kDigitLabels[i + 1];
    keypadKeys[static_cast<size_t>(i)].value = static_cast<int16_t>(i + 1);
  }
  keypadKeys[9].label = kDigitLabels[0];
  keypadKeys[9].value = 0;
  keypadKeys[10].label = ".";
  keypadKeys[10].value = KEYPAD_DOT;
  keypadKeys[10].enabled = allowDecimal;
  keypadKeys[11].label = tr(STR_OK);
  keypadKeys[11].value = KEYPAD_OK;

  fui::KeyGridProps gridProps;
  gridProps.keys = keypadKeys.data();
  gridProps.rows = 4;
  gridProps.cols = 3;
  gridProps.action = ACTION_KEYPAD_KEY;
  gridProps.inputMask = fui::InputTouch;
  if (!mappedInput.hasTouchHardware() && !keypadBackspaceFocused)
    gridProps.selectedIndex = static_cast<int16_t>(keypadRow * 3 + keypadCol);
  gridProps.labelText = theme.bodyText;
  gridProps.labelText.align = fui::TextAlign::Center;
  gridProps.gap = theme.spaceSm;
  // Let cells shrink below the theme's usual touch minimum rather than let
  // ensureMinTouchRect() inflate a hit rect into overlapping a neighboring row or
  // column, which would route a tap to the wrong key. Derived from whichever axis is
  // tighter; on this 800-wide panel it is always the 4-row height, not the 3-column
  // width, but deriving from both keeps the invariant true regardless of orientation.
  const int16_t cellH = static_cast<int16_t>((gridArea.height - gridProps.gap * 3) / 4);
  const int16_t cellW = static_cast<int16_t>((gridArea.width - gridProps.gap * 2) / 3);
  const int16_t tightestCell = std::min<int16_t>(cellH, cellW);
  gridProps.minTouchSize = std::min<int16_t>(theme.minTouchSize, std::max<int16_t>(1, tightestCell));
  gridProps.radius = 3;
  fui::keyGrid(screen.frame(), gridArea, gridProps);
}

std::vector<EpubReaderDrawerActivity::RowId> EpubReaderDrawerActivity::rowsFor(const ReaderDrawerPane pane) const {
  std::vector<RowId> rows;
  if (pane == ReaderDrawerPane::ReaderFont) {
    rows = {RowId::FontSize, RowId::LineSpacing};
#if CROSSINK_SCALABLE_FONTS
    if (sdFontSystem.isScalableFamily(draft.sdFontFamilyName.data())) rows.push_back(RowId::TtfRendering);
#endif
    rows.push_back(RowId::HeaderFont);
    rows.insert(rows.end(), fontNames.size(), RowId::FontChoice);
  }
#if CROSSINK_SCALABLE_FONTS
  if (pane == ReaderDrawerPane::TtfRendering) {
    rows = {RowId::TtfHinting, RowId::TtfRaster};
    if (ttfRenderProfile.hinting == 1) rows.push_back(RowId::TtfInterpreter);
    rows.insert(rows.end(), {RowId::TtfWeight, RowId::TtfSlant, RowId::TtfStemDarkening, RowId::TtfReset});
  }
#endif
  return rows;
}

void EpubReaderDrawerActivity::openPane(const ReaderDrawerPane pane, const int selected) {
  auto rows = rowsFor(pane);
  {
    RenderLock lock;  // render() walks the rows
    uiReady = false;  // no tap on the old rows until the new page is drawn
    state.pane = pane;
    state.paneTopIndex = 0;
    state.selectedIndex = static_cast<int16_t>(selected);
    paneRows = std::move(rows);
    stepEditing = false;
    percentKeypadActive = false;
    percentConfirmLongPressFired = false;
    keypadRow = 0;
    keypadCol = 0;
    keypadBackspaceFocused = false;
  }
  if (pane == ReaderDrawerPane::Percent || pane == ReaderDrawerPane::StablePage) resetKeypadEntry();
  requestUpdate();
}

void EpubReaderDrawerActivity::closePane() {
  if (state.pane == ReaderDrawerPane::Root) {
    closeAndReturn(true);
    return;
  }
#if CROSSINK_SCALABLE_FONTS
  if (state.pane == ReaderDrawerPane::TtfRendering) {
    finishTtfRenderingEdit();
    openPane(ReaderDrawerPane::ReaderFont, 2);  // the row that opened it
    return;
  }
#endif
  openPane(ReaderDrawerPane::Root, rootSelectedIndex);
}

void EpubReaderDrawerActivity::changeTab(const ReaderDrawerTab tab) {
#if CROSSINK_SCALABLE_FONTS
  finishTtfRenderingEdit();
#endif
  uiReady = false;
  state.tab = tab;
  state.pane = ReaderDrawerPane::Root;
  stepEditing = false;
  percentKeypadActive = false;
  state.selectedIndex = 0;
  if (!mappedInput.hasTouchHardware()) buttonFocusActive = false;
  requestUpdate();
}

void EpubReaderDrawerActivity::activateListIndex(const int index) {
  const auto& rows = activeRows();
  if (index < 0 || index >= static_cast<int>(rows.size())) return;
  if (state.pane == ReaderDrawerPane::Root) rootSelectedIndex = index;
  if (rows[index] == RowId::FontChoice) {
    selectFont(index - firstFontRow());
  } else {
    activateRow(rows[index]);
  }
}

void EpubReaderDrawerActivity::activateRow(const RowId row) {
  if (isStepRow(row)) {
    stepEditing = !stepEditing;
    requestUpdate();
    return;
  }
  if (choiceRow(row)) {
    showChoices(row);
    return;
  }
  switch (row) {
    case RowId::ReaderFont:
      discoverFonts();
      openPane(ReaderDrawerPane::ReaderFont);
      return;
#if CROSSINK_SCALABLE_FONTS
    case RowId::TtfRendering:
      ttfRenderProfile = TTF_RENDER_PROFILES.profileFor(draft.sdFontFamilyName.data());
      initialTtfRenderProfile = ttfRenderProfile;
      ttfRenderingChanged = false;
      openPane(ReaderDrawerPane::TtfRendering);
      return;
    case RowId::TtfHinting:
    case RowId::TtfRaster:
    case RowId::TtfInterpreter:
    case RowId::TtfWeight:
    case RowId::TtfSlant:
      showTtfRenderingOptions(row);
      return;
    case RowId::TtfStemDarkening:
      ttfRenderProfile.stemDarkening = !ttfRenderProfile.stemDarkening;
      saveTtfRenderingProfile();
      requestUpdate();
      return;
    case RowId::TtfReset:
      ttfRenderProfile = {};
      saveTtfRenderingProfile();
      openPane(ReaderDrawerPane::TtfRendering);
      return;
#endif
    case RowId::DictionaryFontFamily:
    case RowId::DictionaryFontSize:
      showDictionaryFontOptions(row);
      return;
    case RowId::BookDictionary:
      showBookDictionaries();
      return;
    case RowId::AutoPageTurn:
      showAutoPageTurnTimes();
      return;
    case RowId::GoToPercent:
      openPane(ReaderDrawerPane::Percent);
      return;
    case RowId::GoToStablePage:
      if (!mappedInput.hasTouchHardware()) {
        closeAndReturn(false, EpubReaderMenuAction::GO_TO_STABLE_PAGE, true);
        return;
      }
      openPane(ReaderDrawerPane::StablePage);
      return;
    case RowId::StatusBar:
      if (!mappedInput.hasTouchHardware()) {
        closeAndReturn(false, EpubReaderMenuAction::STATUS_BAR_SETTINGS, true);
        return;
      }
      commitSettings();
      if (auto statusBar =
              makeUniqueNoThrow<StatusBarSettingsActivity>(renderer, mappedInput, true, stablePageCount > 0)) {
        if (beginGlobalSettingsEditCallback) beginGlobalSettingsEditCallback(beginGlobalSettingsEditContext);
        startActivityForResult(std::move(statusBar), [this](const ActivityResult&) {
          if (saveGlobalSettingsCallback) saveGlobalSettingsCallback(saveGlobalSettingsContext);
          if (endGlobalSettingsEditCallback) endGlobalSettingsEditCallback(endGlobalSettingsEditContext);
          requestUpdate();
        });
      }
      return;
    case RowId::Controls:
      if (!mappedInput.hasTouchHardware()) {
        closeAndReturn(false, EpubReaderMenuAction::CONTROLS_OPTIONS, true);
        return;
      }
      commitSettings();
      if (auto controls = makeUniqueNoThrow<ControlsOptionsActivity>(renderer, mappedInput)) {
        if (beginGlobalSettingsEditCallback) beginGlobalSettingsEditCallback(beginGlobalSettingsEditContext);
        startActivityForResult(std::move(controls), [this](const ActivityResult&) {
          if (endGlobalSettingsEditCallback) endGlobalSettingsEditCallback(endGlobalSettingsEditContext);
          requestUpdate();
        });
      }
      return;
    default:
      break;
  }

  const RowInfo& info = rowInfo(row);
  if (info.toggle) {
    draft.*(info.toggle) = !(draft.*(info.toggle));
    // Anti-aliasing changes pixels only. Rebuilding the EPUB section for it
    // makes the page appear to zoom while it reflows.
    const bool previews = row == RowId::TextAa || row == RowId::Focus || row == RowId::GuideDots;
    markSettingChanged((previews ? ReaderSettingsChangeMask::Preview : ReaderSettingsChangeMask::None) |
                       (row == RowId::TextAa ? ReaderSettingsChangeMask::NonLayout : ReaderSettingsChangeMask::Relayout));
    requestUpdate();
  } else if (info.action != EpubReaderMenuAction::GO_HOME) {
    closeAndReturn(false, info.action, info.reopens || !mappedInput.hasTouchHardware());
  }
}

void EpubReaderDrawerActivity::stepRow(const RowId row, const int delta) {
  const auto change = [this](uint8_t& setting, const uint8_t value) {
    if (value == setting) return;
    setting = value;
    markSettingChanged(ReaderSettingsChangeMask::Preview | ReaderSettingsChangeMask::Relayout);
  };
  switch (row) {
    case RowId::FontSize: {
      RenderLock lock;  // the render task loads fonts through the same registry
      const auto sizes = fontPointSizes(draft.sdFontFamilyName.data());
      const int at = closestPointSizeIndex(sizes, draft.readerFontPointSize);
      const uint8_t size = sizes[std::clamp(at + delta, 0, static_cast<int>(sizes.size()) - 1)];
      if (size == draft.readerFontPointSize) return;
      fontPreviewLoading = ReaderUtils::shouldShowFontPreviewLoading(draft.sdFontFamilyName.data());
      change(draft.readerFontPointSize, size);
      return;
    }
    case RowId::LineSpacing:
      change(draft.lineHeightPercent,
             readerDrawerStepValue(draft.lineHeightPercent, delta, LINE_SPACING_STEP,
                                   CrossPointSettings::MIN_LINE_HEIGHT_PERCENT,
                                   CrossPointSettings::MAX_LINE_HEIGHT_PERCENT));
      return;
    case RowId::WordSpacing:
      change(draft.wordSpacing,
             readerDrawerStepValue(draft.wordSpacing, delta, 1, 0, CrossPointSettings::MAX_WORD_SPACING));
      return;
    case RowId::MarginVertical:
    case RowId::MarginHorizontal: {
      uint8_t& margin = row == RowId::MarginVertical ? draft.screenMarginVertical : draft.screenMarginHorizontal;
      change(margin, readerDrawerStepValue(margin, delta, MARGIN_STEP, CrossPointSettings::MIN_SCREEN_MARGIN,
                                           CrossPointSettings::MAX_SCREEN_MARGIN));
      return;
    }
    default:
      return;
  }
}

void EpubReaderDrawerActivity::showSheet(const StrId title, const std::vector<std::string>& options, const int current,
                                         std::function<void(int)> onSelect) {
  if (options.empty()) return;
  optionPopup.show(title, options, current, std::move(onSelect));
  // The page above the drawer is not drawn again when the sheet closes.
  if (mappedInput.hasTouchHardware()) optionPopup.setTopLimit(renderer.getScreenHeight() - drawerHeight());
  requestUpdate();
}

void EpubReaderDrawerActivity::showChoices(const RowId row) {
  const ChoiceRow& choices = *choiceRow(row);
  std::vector<std::string> options;
  for (int i = 0; i < choices.count; ++i) options.emplace_back(I18N.get(choices.choices[i].name));
  showSheet(rowInfo(row).name, options, choiceIndex(choices, draft.*(choices.setting)),
            [this, &choices](const int index) {
              draft.*(choices.setting) = choices.choices[index].value;
              markSettingChanged(choices.change);
            });
}

void EpubReaderDrawerActivity::showBookDictionaries() {
  const auto current = std::find(dictionaryPaths.begin(), dictionaryPaths.end(), bookDictionaryPath);
  showSheet(StrId::STR_BOOK_DICTIONARY, dictionaryLabels,
            current == dictionaryPaths.end() ? -1 : static_cast<int>(current - dictionaryPaths.begin()),
            [this](const int index) {
              if (!saveBookDictionary(dictionaryPaths[index])) return;
              RenderLock lock;
              bookDictionaryPath = dictionaryPaths[index];
            });
}

void EpubReaderDrawerActivity::showAutoPageTurnTimes() {
  std::vector<uint16_t> seconds;
  for (uint16_t s = READER_AUTO_PAGE_TURN_MIN_SECONDS; s <= READER_AUTO_PAGE_TURN_MAX_SECONDS; s += s < 60 ? 5 : 10) {
    seconds.push_back(s);
  }
  // A time set elsewhere to the second stays in the list.
  const auto at = std::lower_bound(seconds.begin(), seconds.end(), autoPageTurnIntervalSeconds);
  const int current = static_cast<int>(at - seconds.begin());
  if (at == seconds.end() || *at != autoPageTurnIntervalSeconds) seconds.insert(at, autoPageTurnIntervalSeconds);
  std::vector<std::string> options;
  for (const uint16_t s : seconds) options.push_back(std::to_string(s) + " s");
  showSheet(StrId::STR_AUTO_TURN_INTERVAL_SECONDS, options, current, [this, seconds](const int index) {
    autoPageTurnIntervalSeconds = seconds[index];
    completeAutoPageTurnSelection();
  });
}

void EpubReaderDrawerActivity::showDictionaryFontOptions(const RowId row) {
  std::vector<std::string> options{tr(STR_DICT_USE_GLOBAL)};
  int current = 0;
  std::vector<uint8_t> sizes;
  {
    RenderLock lock;
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP), true);
    sdFontSystem.refreshIfDirty();
    const auto& registry = sdFontSystem.registry();
    if (row == RowId::DictionaryFontFamily) {
      for (const auto& family : registry.getFamilies()) options.push_back(family.name);
      if (hasDictionaryFontOverride && dictionaryFontFamilyName[0] != '\0') {
        const auto it = std::find(options.begin() + 1, options.end(), dictionaryFontFamilyName);
        current = static_cast<int>(it - options.begin());
        if (it == options.end()) {
          options.push_back(std::string(dictionaryFontFamilyName) + " (" + tr(STR_UNAVAILABLE) + ")");
        }
      }
    } else {
      const char* familyName =
          dictionaryFontFamilyName[0] != '\0' ? dictionaryFontFamilyName : SETTINGS.sdFontFamilyName;
      const auto* family = familyName[0] != '\0' ? registry.findFamily(familyName) : nullptr;
      if (family) sizes = family->availableSizes();
      for (const uint8_t size : sizes) options.push_back(fontSizePointLabel(size));
      const auto it = std::find(sizes.begin(), sizes.end(), dictionaryFontPointSize);
      if (hasDictionaryFontOverride && it != sizes.end()) current = static_cast<int>(it - sizes.begin()) + 1;
    }
  }
  if (row == RowId::DictionaryFontSize) {
    showSheet(StrId::STR_DICTIONARY_FONT_SIZE, options, current, [this, sizes](const int index) {
      selectDictionaryFontSize(index == 0 ? 0 : sizes[index - 1]);
    });
  } else {
    showSheet(StrId::STR_DICTIONARY_FONT, options, current,
              [this, options](const int index) { selectDictionaryFont(index == 0 ? nullptr : options[index].c_str()); });
  }
}

void EpubReaderDrawerActivity::selectDictionaryFont(const char* const name) {
  if (name == nullptr) {
    hasDictionaryFontOverride = false;
    std::snprintf(dictionaryFontFamilyName, sizeof(dictionaryFontFamilyName), "%s",
                  SETTINGS.dictionarySdFontFamilyName);
    dictionaryFontPointSize = SETTINGS.dictionaryFontPointSize;
  } else if (const auto* family = sdFontSystem.registry().findFamily(name)) {
    hasDictionaryFontOverride = true;
    std::snprintf(dictionaryFontFamilyName, sizeof(dictionaryFontFamilyName), "%s", family->name.c_str());
  }
  notifyDictionaryFontChanged();
}

// 0: the size of the global setting.
void EpubReaderDrawerActivity::selectDictionaryFontSize(const uint8_t size) {
  if (hasDictionaryFontOverride) {
    dictionaryFontPointSize = size;
  } else if (size == 0) {
    dictionaryFontPointSize = SETTINGS.dictionaryFontPointSize;
  } else {
    if (dictionaryFontFamilyName[0] == '\0') {
      std::snprintf(dictionaryFontFamilyName, sizeof(dictionaryFontFamilyName), "%s", SETTINGS.sdFontFamilyName);
    }
    if (dictionaryFontFamilyName[0] != '\0') {
      hasDictionaryFontOverride = true;
      dictionaryFontPointSize = size;
    }
  }
  notifyDictionaryFontChanged();
}

void EpubReaderDrawerActivity::notifyDictionaryFontChanged() {
  if (dictionaryFontChangedCallback) {
    dictionaryFontChangedCallback(dictionaryFontChangedContext,
                                  hasDictionaryFontOverride ? dictionaryFontFamilyName : nullptr,
                                  dictionaryFontPointSize);
  }
}

void EpubReaderDrawerActivity::resetKeypadEntry() {
  entryLen = 0;
  entryText[0] = 0;
  // Discard anything typed on a previous visit to this pane along with the buffer,
  // so the readout goes back to the book's actual position rather than a value the
  // user backspaced away from or left without confirming.
  percent = percentSeed;
  stablePage = stablePageSeed;
  requestUpdate();
}

void EpubReaderDrawerActivity::enterPercentKeypad() {
  percentBeforeKeypad = percent;
  if (percent % 100 == 0) {
    std::snprintf(entryText, sizeof(entryText), "%d", percent / 100);
  } else if (percent % 10 == 0) {
    std::snprintf(entryText, sizeof(entryText), "%d.%d", percent / 100, (percent % 100) / 10);
  } else {
    std::snprintf(entryText, sizeof(entryText), "%d.%02d", percent / 100, percent % 100);
  }
  entryLen = static_cast<uint8_t>(std::strlen(entryText));
  keypadRow = 0;
  keypadCol = 0;
  keypadBackspaceFocused = false;
  percentKeypadActive = true;
  requestUpdate();
}

void EpubReaderDrawerActivity::exitPercentKeypad() {
  percent = percentBeforeKeypad;
  percentKeypadActive = false;
  entryLen = 0;
  entryText[0] = 0;
  requestUpdate();
}

void EpubReaderDrawerActivity::adjustPercentSlider(const int steps) {
  const int raw = percent + steps * 100;
  // Keep 100% as a reachable endpoint while preserving the old wrap behavior.
  percent = raw > 0 && raw % 10000 == 0 ? 10000 : ((raw % 10000) + 10000) % 10000;
  requestUpdate();
}

void EpubReaderDrawerActivity::moveKeypadFocus(const int rowDelta, const int colDelta) {
  if (keypadBackspaceFocused) {
    if (rowDelta > 0 || colDelta != 0) keypadBackspaceFocused = false;
  } else if (rowDelta < 0 && keypadRow == 0 && entryLen > 0) {
    keypadBackspaceFocused = true;
  } else {
    keypadRow = static_cast<uint8_t>((keypadRow + rowDelta + 4) % 4);
    keypadCol = static_cast<uint8_t>((keypadCol + colDelta + 3) % 3);
    if (state.pane == ReaderDrawerPane::StablePage && keypadRow == 3 && keypadCol == 1) {
      if (colDelta != 0)
        keypadCol = static_cast<uint8_t>((keypadCol + colDelta + 3) % 3);
      else
        keypadRow = static_cast<uint8_t>((keypadRow + rowDelta + 4) % 4);
    }
  }
  requestUpdate();
}

void EpubReaderDrawerActivity::activateKeypadFocus() {
  if (keypadBackspaceFocused) {
    backspaceKeypadEntry();
    return;
  }
  const int index = keypadRow * 3 + keypadCol;
  if (index == 11) {
    if (percentKeypadActive && entryLen == 0) return;
    if (state.pane == ReaderDrawerPane::Percent)
      completePercentSelection();
    else
      completeStablePageSelection();
  } else if (index == 10) {
    appendKeypadDecimalPoint();
  } else {
    appendKeypadDigit(static_cast<char>('0' + (index == 9 ? 0 : index + 1)));
  }
}

void EpubReaderDrawerActivity::appendKeypadDigit(const char digit) {
  if (entryLen >= sizeof(entryText) - 1) return;
  // Reject a digit that would push the typed value out of range, rather than let the
  // readout show a number Confirm would silently clamp to something else.
  char candidate[sizeof(entryText)];
  std::memcpy(candidate, entryText, entryLen);
  candidate[entryLen] = digit;
  candidate[entryLen + 1] = 0;
  if (state.pane == ReaderDrawerPane::Percent) {
    // Cap at two decimal places: the readout and the stored value both round to
    // hundredths, so a third digit would type something the confirmed value silently
    // rounds away.
    const char* dot = static_cast<const char*>(std::memchr(entryText, '.', entryLen));
    if (dot != nullptr && (entryText + entryLen) - (dot + 1) >= 2) return;
    if (std::strtof(candidate, nullptr) > 100.0f) return;
  } else if (state.pane == ReaderDrawerPane::StablePage) {
    // Page 0 does not exist; clampStablePage() would silently round it up to 1.
    const unsigned long candidateValue = std::strtoul(candidate, nullptr, 10);
    if (candidateValue == 0 || candidateValue > stablePageCount) return;
  }
  entryText[entryLen++] = digit;
  entryText[entryLen] = 0;
  syncKeypadValue();
  requestUpdate();
}

void EpubReaderDrawerActivity::appendKeypadDecimalPoint() {
  if (state.pane != ReaderDrawerPane::Percent) return;
  // Require a leading digit ("0." rather than bare "."): otherwise the readout
  // would show "." while OK silently confirms 0%.
  if (entryLen == 0) return;
  for (uint8_t i = 0; i < entryLen; ++i) {
    if (entryText[i] == '.') return;  // one decimal point at most
  }
  if (entryLen >= sizeof(entryText) - 1) return;
  entryText[entryLen++] = '.';
  entryText[entryLen] = 0;
  syncKeypadValue();
  requestUpdate();
}

void EpubReaderDrawerActivity::backspaceKeypadEntry() {
  if (entryLen == 0) return;
  entryText[--entryLen] = 0;
  if (entryLen == 0) {
    keypadBackspaceFocused = false;
    // Nothing left to parse: go back to the book's actual position rather than
    // leaving the last successfully-parsed (now abandoned) value in place.
    percent = percentKeypadActive ? percentBeforeKeypad : percentSeed;
    stablePage = stablePageSeed;
  } else {
    syncKeypadValue();
  }
  requestUpdate();
}

void EpubReaderDrawerActivity::syncKeypadValue() {
  if (entryLen == 0) return;
  if (state.pane == ReaderDrawerPane::StablePage) {
    stablePage = clampStablePage(static_cast<uint32_t>(std::strtoul(entryText, nullptr, 10)), stablePageCount);
  } else if (state.pane == ReaderDrawerPane::Percent) {
    const float parsed = std::strtof(entryText, nullptr);
    percent = static_cast<int>(std::lround(std::clamp(parsed, 0.0f, 100.0f) * 100.0f));
  }
}

void EpubReaderDrawerActivity::onKeypadKeyEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<EpubReaderDrawerActivity*>(user);
  self->buttonFocusActive = false;
  const int16_t value = event.value;
  if (value == KEYPAD_OK) {
    if (self->state.pane == ReaderDrawerPane::Percent) {
      self->completePercentSelection();
    } else if (self->state.pane == ReaderDrawerPane::StablePage) {
      self->completeStablePageSelection();
    }
  } else if (value == KEYPAD_DOT) {
    self->appendKeypadDecimalPoint();
  } else {
    self->appendKeypadDigit(static_cast<char>('0' + value));
  }
}

void EpubReaderDrawerActivity::onKeypadBackspaceEvent(const fui::ActionEvent&, void* user) {
  auto* self = static_cast<EpubReaderDrawerActivity*>(user);
  self->buttonFocusActive = false;
  self->backspaceKeypadEntry();
}

void EpubReaderDrawerActivity::completePercentSelection() {
  const bool changed = didChangeSettings;
  commitSettings();
  MenuResult menu{static_cast<int>(EpubReaderMenuAction::GO_TO_PERCENT), draft.orientation, changed};
  menu.drawerState = state;
  menu.changeMask = changeMask;
  // Centipercent (0-10000); the receiving jumpToPercent() divides back to 0.0-100.0.
  menu.drawerValue = static_cast<int16_t>(percent);
  setResult(std::move(menu));
  finish();
}

void EpubReaderDrawerActivity::completeStablePageSelection() {
  const bool changed = didChangeSettings;
  commitSettings();
  MenuResult menu{static_cast<int>(EpubReaderMenuAction::GO_TO_STABLE_PAGE), draft.orientation, changed};
  menu.drawerState = state;
  menu.changeMask = changeMask;
  menu.drawerPage = stablePage;
  setResult(std::move(menu));
  finish();
}

void EpubReaderDrawerActivity::completeAutoPageTurnSelection() {
  const bool changed = didChangeSettings;
  commitSettings();
  MenuResult menu{static_cast<int>(EpubReaderMenuAction::AUTO_PAGE_TURN), draft.orientation, changed};
  menu.drawerState = state;
  menu.changeMask = changeMask;
  menu.drawerValue = static_cast<int16_t>(autoPageTurnIntervalSeconds);
  setResult(std::move(menu));
  finish();
}

void EpubReaderDrawerActivity::moveSelection(const bool forward, const bool page) {
  const auto& rows = activeRows();
  const int count = static_cast<int>(rows.size());
  if (count <= 0) return;
  const auto next = [&](const int index) {
    return forward ? ButtonNavigator::nextIndex(index, count) : ButtonNavigator::previousIndex(index, count);
  };
  int index = state.selectedIndex;
  if (!mappedInput.hasTouchHardware() && state.pane == ReaderDrawerPane::Root && !buttonFocusActive) {
    index = forward ? 0 : count - 1;
  } else if (page) {
    index = forward ? ButtonNavigator::nextPageIndex(index, count, visibleRows)
                    : ButtonNavigator::previousPageIndex(index, count, visibleRows);
  } else {
    index = next(index);
  }
  for (int tries = 0; tries < count && isReaderDrawerHeader(rows[index]); ++tries) index = next(index);
  state.selectedIndex = static_cast<int16_t>(index);
  buttonFocusActive = true;  // buildRows() scrolls to it
  requestUpdate();
}

void EpubReaderDrawerActivity::scrollBy(const int delta) {
  buttonFocusActive = false;
  int16_t& top =
      state.pane == ReaderDrawerPane::Root ? state.rootTopIndex[static_cast<size_t>(state.tab)] : state.paneTopIndex;
  top = static_cast<int16_t>(
      std::clamp(top + delta, 0, std::max(0, static_cast<int>(activeRows().size()) - 1)));  // buildRows() trims it
  requestUpdate();
}

bool EpubReaderDrawerActivity::saveBookDictionary(const std::string& path) {
  if (!epub) return false;
  HalFile file;
  const std::string target = epub->getCachePath() + "/dictionary.bin";
  if (!Storage.openFileForWrite("ERDM", target, file)) {
    LOG_ERR("ERDM", "Could not save per-book dictionary");
    return false;
  }
  const bool ok =
      path.empty() || file.write(reinterpret_cast<const uint8_t*>(path.c_str()), path.size()) == path.size();
  file.close();
  if (!ok) LOG_ERR("ERDM", "Short write saving per-book dictionary");
  return ok;
}

void EpubReaderDrawerActivity::renderPreviewContents(const ReaderSettingsDraft& previewSettings,
                                                     const int previewFontId) {
  const fui::Rect preview = previewBounds();
  renderer.fillRect(preview.x, preview.y, preview.width, preview.height, ReaderUtils::readerDarkModeEnabled());
  renderPreviewText(previewSettings, previewFontId);
  if (CROSSINK_APP_READER_SAMPLE_PREVIEW) {
    const auto& metrics = UITheme::getInstance().getMetrics();
    const int labelTextHeight = renderer.getTextHeight(UI_10_FONT_ID);
    const int noteHeight = previewSettings.textAntiAliasing ? labelTextHeight + 2 : 0;
    const char* name = previewSettings.sdFontFamilyName[0]
                           ? previewSettings.sdFontFamilyName.data()
                           : (previewSettings.fontFamily == 0 ? tr(STR_LEXEND_DECA) : tr(STR_BITTER));
    char label[128];
    std::snprintf(label, sizeof(label), "%s \"%s\", %upt", tr(STR_PREVIEW), name, previewSettings.readerFontPointSize);
    const int labelY = preview.bottom() - metrics.previewPadding - labelTextHeight - noteHeight;
    const int separatorY = labelY - 4;
    renderer.drawLine(preview.x, separatorY, preview.right() - 1, separatorY, ReaderUtils::readerForegroundBlack());
    renderer.beginTextClip(preview.x, preview.y, preview.width, preview.height);
    renderer.drawText(UI_10_FONT_ID, preview.x + metrics.previewPadding, labelY, label,
                      ReaderUtils::readerForegroundBlack());
    if (previewSettings.textAntiAliasing) {
      std::snprintf(label, sizeof(label), "%s: %s", tr(STR_TEXT_AA), tr(STR_PREVIEW_UNAVAILABLE));
      renderer.drawText(SMALL_FONT_ID, preview.x + metrics.previewPadding, labelY + labelTextHeight + 6, label,
                        ReaderUtils::readerForegroundBlack());
    }
    renderer.endTextClip();
    renderer.drawLine(preview.x, preview.bottom() - 1, preview.right() - 1, preview.bottom() - 1,
                      ReaderUtils::readerForegroundBlack());
  }
}

void EpubReaderDrawerActivity::renderPreviewText(const ReaderSettingsDraft& previewSettings, const int previewFontId) {
  if (CROSSINK_APP_READER_SAMPLE_PREVIEW) {
    renderSamplePreviewText(previewSettings, previewFontId);
    return;
  }
  const fui::Rect preview = previewBounds();
  const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, false, false);
  const int clipTop = std::max<int>(preview.y, safe.y);
  const int clipBottom = std::min<int>(preview.bottom(), safe.y + safe.height);
  const int clipHeight = std::max(0, clipBottom - clipTop);
  const bool sourceLayout = !previewFontMetricsChanged && previewSettings.fontFamily == sourceSettings.fontFamily &&
                            previewSettings.readerFontPointSize == sourceSettings.readerFontPointSize &&
                            previewSettings.sdFontFamilyName == sourceSettings.sdFontFamilyName &&
                            previewSettings.lineHeightPercent == sourceSettings.lineHeightPercent &&
                            previewSettings.wordSpacing == sourceSettings.wordSpacing &&
                            previewSettings.screenMarginVertical == sourceSettings.screenMarginVertical &&
                            previewSettings.screenMarginHorizontal == sourceSettings.screenMarginHorizontal &&
                            previewSettings.paragraphAlignment == sourceSettings.paragraphAlignment &&
                            previewSettings.focusReadingEnabled == sourceSettings.focusReadingEnabled &&
                            previewSettings.guideReadingEnabled == sourceSettings.guideReadingEnabled;
  if (sourceLayout && EpubReaderPreviewModel::RETAINS_SOURCE_BLOCKS) {
    renderer.beginTextClip(safe.x, clipTop, safe.width, clipHeight);
    previewModel->renderSource(renderer, previewFontId, ReaderUtils::readerForegroundBlack());
    renderer.endTextClip();
    return;
  }
  int orientedTop, orientedRight, orientedBottom, orientedLeft;
  renderer.getOrientedViewableTRBL(&orientedTop, &orientedRight, &orientedBottom, &orientedLeft);
  (void)orientedRight;
  (void)orientedBottom;
  (void)orientedLeft;
  const int clockReservation = ReaderUtils::getTopStatusBarReservedHeight(renderer);
  const int previewYOffset =
      orientedTop + std::max(static_cast<int>(previewSettings.screenMarginVertical),
                             clockReservation > 0 ? clockReservation + ReaderUtils::TOP_STATUS_BAR_TEXT_PADDING : 0);
  const int previewWidth =
      std::max(1, renderer.getScreenWidth() - static_cast<int>(previewSettings.screenMarginHorizontal) * 2);
  renderer.beginTextClip(safe.x, clipTop, safe.width, clipHeight);
  previewModel->renderText(renderer, previewFontId, previewSettings.screenMarginHorizontal, previewYOffset,
                           previewWidth, previewSettings.lineHeightPercent, previewSettings.wordSpacing,
                           previewSettings.paragraphAlignment, previewSettings.focusReadingEnabled,
                           previewSettings.guideReadingEnabled, ReaderUtils::readerForegroundBlack());
  renderer.endTextClip();
}

void EpubReaderDrawerActivity::renderSamplePreviewText(const ReaderSettingsDraft& settings, const int fontId) {
  if (!previewModel || !previewModel->valid()) return;
  const auto& metrics = UITheme::getInstance().getMetrics();
  const fui::Rect area = previewBounds();
  const int labelTextHeight = renderer.getTextHeight(UI_10_FONT_ID);
  const int labelHeight =
      labelTextHeight + (settings.textAntiAliasing ? labelTextHeight + 2 : 0) + metrics.previewPadding + 8;
  const int textHeight = std::max(0, area.height - labelHeight - metrics.previewPadding);
  // The sample is a short page: show top AND bottom margins proportionally
  // to its height, while horizontal margins and font sizes remain actual pixels.
  const int marginY =
      settings.screenMarginVertical * textHeight / std::max(1, static_cast<int>(renderer.getScreenHeight()));
  const int marginX = settings.screenMarginHorizontal;
  const int top = area.y + metrics.previewPadding + marginY;
  const int width = std::max(1, area.width - marginX * 2);
  renderer.beginTextClip(area.x + marginX, top, width, std::max(0, textHeight - marginY * 2));
  previewModel->renderText(renderer, fontId, area.x + marginX, top, width, settings.lineHeightPercent,
                           settings.wordSpacing, settings.paragraphAlignment, settings.focusReadingEnabled,
                           settings.guideReadingEnabled, ReaderUtils::readerForegroundBlack(),
                           top + std::max(0, textHeight - marginY * 2));
  renderer.endTextClip();
}

void EpubReaderDrawerActivity::renderPreviewUnavailable() {
  const fui::Rect preview = previewBounds();
  renderer.fillRect(preview.x, preview.y, preview.width, preview.height, ReaderUtils::readerDarkModeEnabled());
  renderer.drawCenteredText(UI_12_FONT_ID, preview.y + preview.height / 2, tr(STR_PREVIEW_UNAVAILABLE),
                            ReaderUtils::readerForegroundBlack());
}

bool EpubReaderDrawerActivity::renderPreview(int& previewFontId,
                                             std::optional<FontCacheManager::PrewarmScope>& prewarmScope) {
  previewFontId = -1;
#if CROSSINK_APP_READER_SAMPLE_PREVIEW
  if (!showsSamplePreview()) return false;
#endif
  if (!previewDirty) return false;
  previewDirty = false;
  const auto releasePreviewIfBelowReserve = [this, &previewFontId] {
    if (!ownedPreviewModel) return false;
    const auto heap = MemoryBudget::snapshot();
    if (MemoryBudget::hasHeap(heap, MemoryBudget::EPUB_TEXT_LAYOUT_MIN_FREE,
                              MemoryBudget::EPUB_TEXT_LAYOUT_MIN_MAX_ALLOC))
      return false;
    LOG_ERR("ERDM", "Button preview exhausted EPUB layout reserve: free=%u maxAlloc=%u", heap.freeHeap,
            heap.maxAllocHeap);
    restoreReaderDraftFont(draft, lastGoodPreviewSettings);
    previewUnavailable = true;
    previewFontId = -1;
    renderPreviewUnavailable();
    return true;
  };
  if (!previewModel || !previewModel->valid()) {
    if (previewUnavailable) {
      renderPreviewUnavailable();
      return false;
    }
    if (!previewFontMetricsChanged) return false;
    const fui::Rect preview = previewBounds();
    renderer.fillRect(preview.x, preview.y, preview.width, preview.height, ReaderUtils::readerDarkModeEnabled());
    return true;
  }
  if (CROSSINK_APP_READER_SAMPLE_PREVIEW && releasePreviewIfBelowReserve()) return false;
  if (fontPreviewLoading) {
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP), true);
    fontPreviewLoading = false;
  }
  const ReaderSettingsDraft previewSettings = draft;
  const ReaderSettingsDraft liveSettings = captureSettings();
  applySettings(previewSettings);
  sdFontSystem.ensureLoaded(renderer);
  previewFontId = SETTINGS.getReaderFontId();
  const bool fontLoaded =
      previewSettings.sdFontFamilyName[0] == '\0' ||
      sdFontSystem.resolveFontId(previewSettings.sdFontFamilyName.data(), previewSettings.readerFontPointSize) != 0;
  applySettings(liveSettings);
  if (!fontLoaded && ownedPreviewModel) {
    LOG_ERR("ERDM", "Could not load selected SD font for button preview");
    restoreReaderDraftFont(draft, lastGoodPreviewSettings);
    previewUnavailable = true;
    previewFontId = -1;
    renderPreviewUnavailable();
    return false;
  }
  if (auto* fontCacheManager = renderer.getFontCacheManager()) {
    prewarmScope.emplace(*fontCacheManager, FontCacheManager::PreparationPolicy::Normal);
    renderPreviewContents(previewSettings,
                          previewFontId);  // Scan the page text before loading the selected font's glyphs.
    if (!prewarmScope->endScanAndPrewarm() && ownedPreviewModel) {
      LOG_ERR("ERDM", "Could not prewarm selected font for button preview");
      restoreReaderDraftFont(draft, lastGoodPreviewSettings);
      previewUnavailable = true;
      previewFontId = -1;
      renderPreviewUnavailable();
      return false;
    }
    if (releasePreviewIfBelowReserve()) return false;
  }
  renderPreviewContents(previewSettings, previewFontId);
  if (releasePreviewIfBelowReserve()) return false;
  lastGoodPreviewSettings = draft;
  previewUnavailable = false;
  return true;
}

void EpubReaderDrawerActivity::renderPreviewWithAntiAliasing(const int previewFontId) {
  if (!previewModel || !previewModel->valid()) return;

  const ReaderSettingsDraft previewSettings = draft;
  // The BW refresh has already drawn the reader preview and drawer. Re-render
  // only preview text into the grayscale planes so the drawer stays crisp.
  ReaderUtils::renderAntiAliased(
      renderer, [this, &previewSettings, previewFontId] { renderPreviewText(previewSettings, previewFontId); });
}

void EpubReaderDrawerActivity::loop() {
  if (optionPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return;
  if (!buttonFocusActive) stepEditing = false;
  if (mappedInput.wasBottomEdgeUpSwipe()) {
    closeAndReturn(false, EpubReaderMenuAction::GO_HOME, false);
    return;
  }
  if (DrawerHandle::wasDismissSwipe(mappedInput, drawerHandleRect,
                                    mappedInput.hasTouchHardware() ? fui::SheetEdge::Bottom : fui::SheetEdge::Top)) {
    closeAndReturn(true);
    return;
  }
  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down) {
    scrollBy(swipe == MappedInputManager::SwipeDir::Up ? visibleRows : -visibleRows);
    return;
  }
  fui::InputSnapshot snap{};
  if (uiReady) {
    snap = touchSnapshotFrom(mappedInput);
    // Everything here activates on release. Do not route the touch-down edge, otherwise a
    // swipe briefly paints the row where the finger landed as pressed.
    snap.touchPressed = false;
    if (snap.touchHeld || snap.touchReleased) {
      const auto event = app.route(snap);
      if (event) {
        if (app.invalidated()) requestUpdate();
        return;
      }
    }
  }
  // Holding Confirm enters the Percent keypad (or deletes a digit there).
  // Swallow that hold's release so it cannot also jump to a location.
  if (!mappedInput.hasTouchHardware() && state.pane == ReaderDrawerPane::Percent && percentConfirmLongPressFired) {
    if (!mappedInput.isPressed(MappedInputManager::Button::Confirm)) percentConfirmLongPressFired = false;
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    if (stepEditing) {
      stepEditing = false;
      requestUpdate();
      return;
    }
    if (!mappedInput.hasTouchHardware() && state.pane == ReaderDrawerPane::Root && buttonFocusActive) {
      buttonFocusActive = false;
      requestUpdate();
      return;
    }
    buttonFocusActive = true;
    if (!mappedInput.hasTouchHardware() && state.pane == ReaderDrawerPane::Percent && percentKeypadActive) {
      exitPercentKeypad();
      return;
    }
    closePane();
    return;
  }
  if (!mappedInput.hasTouchHardware() && state.pane == ReaderDrawerPane::Percent) {
    // getHeldTime() can include another held button in a chord. Confirm's own
    // long press only counts while no directional button is held.
    const bool directionHeld = mappedInput.isPressed(MappedInputManager::Button::Left) ||
                               mappedInput.isPressed(MappedInputManager::Button::Right) ||
                               mappedInput.isPressed(MappedInputManager::Button::Up) ||
                               mappedInput.isPressed(MappedInputManager::Button::Down);
    if (!directionHeld && mappedInput.isPressed(MappedInputManager::Button::Confirm) &&
        mappedInput.getHeldTime() >= PERCENT_KEYPAD_LONG_PRESS_MS) {
      percentConfirmLongPressFired = true;
      if (percentKeypadActive)
        backspaceKeypadEntry();
      else
        enterPercentKeypad();
      return;
    }
    if (percentKeypadActive) {
      if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
        activateKeypadFocus();
        return;
      }
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left}, [this] { moveKeypadFocus(0, -1); });
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right}, [this] { moveKeypadFocus(0, 1); });
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up}, [this] { moveKeypadFocus(-1, 0); });
      buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down}, [this] { moveKeypadFocus(1, 0); });
      return;
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      completePercentSelection();
      return;
    }
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left}, [this] { adjustPercentSlider(-1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right}, [this] { adjustPercentSlider(1); });
    const int upStep = deviceHasEdgeSideButtons(gpio) ? -10 : 10;
    const int downStep = -upStep;
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up},
                                         [this, upStep] { adjustPercentSlider(upStep); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down},
                                         [this, downStep] { adjustPercentSlider(downStep); });
    return;
  }
  const auto left = mappedInput.menuButton(MappedInputManager::Button::Left);
  const auto right = mappedInput.menuButton(MappedInputManager::Button::Right);
  const auto up = mappedInput.menuButton(MappedInputManager::Button::Up);
  const auto down = mappedInput.menuButton(MappedInputManager::Button::Down);
  if (stepEditing && state.selectedIndex < static_cast<int>(activeRows().size())) {
    const RowId row = activeRows()[state.selectedIndex];
    for (const int delta : {-1, 1}) {
      const auto first = delta < 0 ? left : right;
      const auto second = delta < 0 ? up : down;
      buttonNavigator.onRelease({first, second}, [this, row, delta] { stepRow(row, delta); });
      // A held button changes the value without a screen refresh for each step; the release draws it.
      buttonNavigator.onContinuous({first, second}, [this, row, delta] { stepRow(row, delta); });
      if (mappedInput.wasReleased(first) || mappedInput.wasReleased(second)) requestUpdate();
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) activateRow(row);
    return;
  }
  buttonNavigator.onRelease({down, down}, [this] { moveSelection(true, false); });
  buttonNavigator.onRelease({up, up}, [this] { moveSelection(false, false); });
  buttonNavigator.onContinuous({down, down}, [this] { moveSelection(true, true); });
  buttonNavigator.onContinuous({up, up}, [this] { moveSelection(false, true); });
  if (state.pane == ReaderDrawerPane::Root) {
    buttonNavigator.onRelease({right, right}, [this] { changeTab(adjacentReaderDrawerTab(state.tab, true)); });
    buttonNavigator.onRelease({left, left}, [this] { changeTab(adjacentReaderDrawerTab(state.tab, false)); });
    buttonNavigator.onContinuous({right, right}, [this] { changeTab(adjacentReaderDrawerTab(state.tab, true)); });
    buttonNavigator.onContinuous({left, left}, [this] { changeTab(adjacentReaderDrawerTab(state.tab, false)); });
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    if (!mappedInput.hasTouchHardware() && state.pane == ReaderDrawerPane::Root && !buttonFocusActive) {
      changeTab(adjacentReaderDrawerTab(state.tab, true));
      return;
    }
    buttonFocusActive = true;
    if (state.pane == ReaderDrawerPane::Percent) {
      completePercentSelection();
      return;
    }
    if (state.pane == ReaderDrawerPane::StablePage) {
      completeStablePageSelection();
      return;
    }
    activateListIndex(state.selectedIndex);
  }
}

void EpubReaderDrawerActivity::render(RenderLock&&) {
  if (optionPopup.processRender(renderer, mappedInput)) return;
  const bool buttonDevice = !mappedInput.hasTouchHardware();
  const int16_t drawerEdge =
      buttonDevice ? drawerHeight() : static_cast<int16_t>(renderer.getScreenHeight() - drawerHeight());
  if (previousDrawerEdge >= 0 && drawerEdge != previousDrawerEdge) {
    // Only the touch sheet changes height; redraw newly exposed reader pixels.
    if (drawerEdge > previousDrawerEdge) {
      const int16_t exposedTop = std::min(drawerEdge, previousDrawerEdge);
      renderer.fillRect(0, exposedTop, renderer.getScreenWidth(), std::abs(drawerEdge - previousDrawerEdge),
                        ReaderUtils::readerDarkModeEnabled());
      previewDirty = true;
    }
  }
  previousDrawerEdge = drawerEdge;
  int previewFontId = -1;
  // Keep prewarmed glyphs resident through the BW and optional touch grayscale passes.
  std::optional<FontCacheManager::PrewarmScope> previewPrewarmScope;
  bool previewRendered;
#if !CROSSINK_APP_READER_SAMPLE_PREVIEW
  previewRendered = renderPreview(previewFontId, previewPrewarmScope);
#endif
  uiReady = false;
  if (CROSSINK_APP_READER_SAMPLE_PREVIEW && fontPreviewLoading) {
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP), true);
    fontPreviewLoading = false;
  }
  app.setDevice(uiTarget.deviceContext());
  app.render();
  if (buttonDevice) drawButtonBookHeader();
#if CROSSINK_APP_READER_SAMPLE_PREVIEW
  previewDirty = true;  // The full-screen UI cleared the sample area as well.
  previewRendered = renderPreview(previewFontId, previewPrewarmScope);
  if (showsSamplePreview() && previewUnavailable) {
    app.render();  // A failed font selection rolled the draft back; repaint its values too.
    drawButtonBookHeader();
    renderPreviewUnavailable();
  }
#endif
  uiReady = true;
  if (!mappedInput.hasTouchHardware()) {
    const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
    if (safe.y > 0) renderer.fillRect(0, 0, renderer.getScreenWidth(), safe.y, false);
    if (safe.x > 0) renderer.fillRect(0, 0, safe.x, renderer.getScreenHeight(), false);
    const int right = renderer.getScreenWidth() - safe.x - safe.width;
    const int bottom = renderer.getScreenHeight() - safe.y - safe.height;
    if (right > 0) renderer.fillRect(safe.x + safe.width, 0, right, renderer.getScreenHeight(), false);
    if (bottom > 0) renderer.fillRect(0, safe.y + safe.height, renderer.getScreenWidth(), bottom, false);

    const char* confirmLabel = tr(STR_SELECT);
    if (stepEditing) {
      confirmLabel = tr(STR_OK);
    } else if (state.pane == ReaderDrawerPane::Root && !buttonFocusActive) {
      confirmLabel = tr(STR_NEXT_FIELD);
    }
    const bool horizontalFront =
        state.pane != ReaderDrawerPane::Percent && !deviceUsesHorizontalSideButtonsForMenus(gpio);
    const char* previousLabel = horizontalFront ? tr(STR_DIR_LEFT) : tr(STR_DIR_UP);
    const char* nextLabel = horizontalFront ? tr(STR_DIR_RIGHT) : tr(STR_DIR_DOWN);
    if (state.pane == ReaderDrawerPane::Percent && percentKeypadActive) {
      previousLabel = tr(STR_DIR_LEFT);
      nextLabel = tr(STR_DIR_RIGHT);
    } else if (state.pane == ReaderDrawerPane::Percent) {
      previousLabel = "-1";
      nextLabel = "+1";
    } else if (stepEditing) {
      previousLabel = "-";
      nextLabel = "+";
    }
    const auto labels =
        mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), confirmLabel, previousLabel, nextLabel);
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4, true);
  }
  renderer.displayBuffer(HalDisplay::FAST_REFRESH);
  // Button menus repaint the sample on every navigation step. A grayscale pass
  // here would add a second panel refresh and flash the preview each time.
  if (!CROSSINK_APP_READER_SAMPLE_PREVIEW &&
      shouldRenderReaderDrawerAntiAliasing(previewRendered, draft.textAntiAliasing,
                                           ReaderUtils::readerForegroundBlack()) &&
      !sdFontSystem.fontUsesMonochromeRaster(renderer, previewFontId, draft.sdFontFamilyName.data())) {
    renderPreviewWithAntiAliasing(previewFontId);
  }
}

const char* EpubReaderDrawerActivity::paneTitle() const {
  switch (state.pane) {
    case ReaderDrawerPane::ReaderFont:
      return tr(STR_FONT_AND_SIZE);
    case ReaderDrawerPane::Percent:
      return tr(STR_GO_TO_PERCENT);
    case ReaderDrawerPane::StablePage:
      return tr(STR_GO_TO_STABLE_PAGE);
    case ReaderDrawerPane::TtfRendering:
      return tr(STR_TTF_RENDERING);
    default:
      return "";
  }
}

const char* EpubReaderDrawerActivity::rowLabel(const RowId row, const int index) const {
  if (row == RowId::FontChoice) return fontNames[index - firstFontRow()].c_str();
  if (row == RowId::BookmarkToggle && isCurrentPageBookmarked) return tr(STR_REMOVE_BOOKMARK);
  if (row == RowId::ToggleCompleted && isBookCompleted) return tr(STR_MARK_UNFINISHED);
#if CROSSINK_SCALABLE_FONTS
  if (isTtfRow(row)) return TtfRenderOptionsActivity::rowLabel(ttfRow(row));
#endif
  return I18N.get(rowInfo(row).name);
}

const char* EpubReaderDrawerActivity::rowValue(const RowId row, char* buffer, const size_t bufferSize) const {
  if (const ChoiceRow* choices = choiceRow(row)) {
    return I18N.get(choices->choices[choiceIndex(*choices, draft.*(choices->setting))].name);
  }
#if CROSSINK_SCALABLE_FONTS
  if (isTtfRow(row) && row != RowId::TtfReset) {
    return TtfRenderOptionsActivity::rowValue(ttfRow(row), ttfRenderProfile);
  }
#endif
  switch (row) {
    case RowId::FontSize:
      std::snprintf(buffer, bufferSize, "%u pt", draft.readerFontPointSize);
      return buffer;
    case RowId::LineSpacing:
      std::snprintf(buffer, bufferSize, "%u%%", draft.lineHeightPercent);
      return buffer;
    case RowId::WordSpacing:
      std::snprintf(buffer, bufferSize, "%u", draft.wordSpacing);
      return buffer;
    case RowId::MarginVertical:
      std::snprintf(buffer, bufferSize, "%u", draft.screenMarginVertical);
      return buffer;
    case RowId::MarginHorizontal:
      std::snprintf(buffer, bufferSize, "%u", draft.screenMarginHorizontal);
      return buffer;
    case RowId::BookDictionary:
      if (bookDictionaryPath.empty()) return tr(STR_DICT_USE_GLOBAL);
      for (size_t i = 1; i < dictionaryPaths.size(); ++i) {
        if (dictionaryPaths[i] == bookDictionaryPath) return dictionaryLabels[i].c_str();
      }
      return tr(STR_UNAVAILABLE);
    case RowId::DictionaryFontFamily:
      return hasDictionaryFontOverride ? dictionaryFontFamilyName : tr(STR_DICT_USE_GLOBAL);
    case RowId::DictionaryFontSize:
      if (!hasDictionaryFontOverride || dictionaryFontPointSize == 0) return tr(STR_DICT_USE_GLOBAL);
      std::snprintf(buffer, bufferSize, "%u pt", dictionaryFontPointSize);
      return buffer;
    case RowId::AutoPageTurn:
      std::snprintf(buffer, bufferSize, "%u s", autoPageTurnIntervalSeconds);
      return buffer;
    default:
      return nullptr;
  }
}

bool EpubReaderDrawerActivity::rowIsToggle(const RowId row) const {
  return rowInfo(row).toggle != nullptr || row == RowId::TrackBookStats || row == RowId::TtfStemDarkening;
}

bool EpubReaderDrawerActivity::rowToggleValue(const RowId row) const {
  if (row == RowId::TrackBookStats) return bookStatsEnabled;
#if CROSSINK_SCALABLE_FONTS
  if (row == RowId::TtfStemDarkening) return ttfRenderProfile.stemDarkening;
#endif
  const auto toggle = rowInfo(row).toggle;
  return toggle != nullptr && draft.*toggle != 0;
}
