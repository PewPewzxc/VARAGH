#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

enum class EpubReaderMenuAction : uint8_t {
  SELECT_CHAPTER,
  FIND_IN_BOOK,
  FOOTNOTES,
  GO_TO_PERCENT,
  GO_TO_STABLE_PAGE,
  AUTO_PAGE_TURN,
  ROTATE_SCREEN,
  SCREENSHOT,
  DISPLAY_QR,
  GO_HOME,
  SYNC,
  NEARBY_POSITION_SYNC,
  SEND_NEARBY_BOOK,
  DELETE_STATS,
  DELETE_CACHE,
  RESET_READING_PACE,
  READING_STATS,
  TOGGLE_BOOK_STATS_TRACKING,
  TOGGLE_COMPLETED,
  READER_OPTIONS,
  CONTROLS_OPTIONS,
  BOOKMARK_TOGGLE,
  VIEW_BOOKMARKS,
  DELETE_BOOKMARKS,
  SAVE_CLIPPING,
  VIEW_CLIPPINGS,
  LOOKUP,
  LOOKUP_HISTORY,
  SET_BOOK_DICTIONARY,
  STATUS_BAR_SETTINGS,
  RESET_BOOK_READER_SETTINGS,
  PREVIOUS_PLACE,
  ZOOM_PICTURE,
};

enum class ReaderDrawerTab : uint8_t { Font = 0, Layout = 1, More = 2, Location = 3, Settings = 4, Count };

constexpr size_t READER_DRAWER_TAB_COUNT = static_cast<size_t>(ReaderDrawerTab::Count);
constexpr ReaderDrawerTab adjacentReaderDrawerTab(const ReaderDrawerTab tab, const bool forward) {
  const size_t current = static_cast<size_t>(tab);
  return static_cast<ReaderDrawerTab>((current + (forward ? 1 : READER_DRAWER_TAB_COUNT - 1)) %
                                      READER_DRAWER_TAB_COUNT);
}
constexpr uint16_t READER_AUTO_PAGE_TURN_MIN_SECONDS = 5;
constexpr uint16_t READER_AUTO_PAGE_TURN_MAX_SECONDS = 120;

// The numbers travel through a restart (PendingOverlayResume): keep them.
enum class ReaderDrawerPane : uint8_t {
  Root = 0,
  ReaderFont = 1,
  Percent = 6,
  StablePage = 7,
  TtfRendering = 12,
};

enum class ReaderDrawerCatalogItem : uint8_t {
  HeaderText,
  HeaderBook,
  HeaderMargins,
  HeaderGoTo,
  HeaderReading,
  HeaderShare,
  HeaderFont,
  ReaderFont,
  TtfRendering,
  LineSpacing,
  WordSpacing,
  TextAa,
  Focus,
  GuideDots,
  MarginVertical,
  MarginHorizontal,
  Orientation,
  Alignment,
  Hyphenation,
  PublisherPages,
  ExtraSpacing,
  ForceIndents,
  EmbeddedStyle,
  Images,
  SelectChapter,
  FindInBook,
  GoToPercent,
  GoToStablePage,
  BookmarkToggle,
  ViewBookmarks,
  Screenshot,
  DisplayQr,
  Footnotes,
  Lookup,
  LookupHistory,
  SaveClipping,
  ViewClippings,
  DeleteBookmarks,
  StatusBar,
  BookDictionary,
  RenderMode,
  IndexingMethod,
  ToggleCompleted,
  Controls,
  ResetReadingPace,
  DeleteCache,
  DeleteStats,
  AutoPageTurn,
  FontSize,
  FontChoice,  // one row per font, in the order of the font list
  DictionaryFontFamily,
  DictionaryFontSize,
  TtfHinting,
  TtfRaster,
  TtfInterpreter,
  TtfWeight,
  TtfSlant,
  TtfStemDarkening,
  TtfReset,
  ResetBookReaderSettings,
  ReadingStats,
  TrackBookStats,
  SyncProgress,
  NearbyPositionSync,
  SendNearbyBook,
  PreviousPlace,
  ZoomPicture,
};

struct ReaderDrawerAvailability {
  bool hasFootnotes = false;
  bool hasDictionary = false;
  bool hasBookmarks = false;
  bool hasClippings = false;
  bool showReadingPaceReset = false;
  bool hasStablePageNumbers = false;
  bool buttonDevice = false;
  bool globalStatsEnabled = true;
  bool bookStatsEnabled = true;
  bool hasPreviousPlace = false;
  bool hasPicture = false;
};

struct ReaderDrawerTabCatalog {
  std::array<ReaderDrawerCatalogItem, 14> items{};
  uint8_t count = 0;

  constexpr void add(const ReaderDrawerCatalogItem item) { items[count++] = item; }
};

using ReaderDrawerCatalog = std::array<ReaderDrawerTabCatalog, READER_DRAWER_TAB_COUNT>;

constexpr bool isReaderDrawerHeader(const ReaderDrawerCatalogItem item) {
  return item <= ReaderDrawerCatalogItem::HeaderFont;
}

// Order and names follow Settings > Reading and its Page Layout.
constexpr ReaderDrawerCatalog makeReaderDrawerCatalog(const ReaderDrawerAvailability available) {
  using Item = ReaderDrawerCatalogItem;
  ReaderDrawerCatalog catalog{};
  auto& font = catalog[static_cast<size_t>(ReaderDrawerTab::Font)];
  for (const Item item :
       {Item::ReaderFont, Item::HeaderText, Item::DictionaryFontFamily, Item::DictionaryFontSize, Item::WordSpacing,
        Item::TextAa, Item::HeaderBook, Item::PublisherPages, Item::EmbeddedStyle, Item::Images, Item::Focus,
        Item::GuideDots, Item::IndexingMethod})
    font.add(item);

  auto& layout = catalog[static_cast<size_t>(ReaderDrawerTab::Layout)];
  for (const Item item : {Item::Orientation, Item::Alignment, Item::Hyphenation, Item::ExtraSpacing,
                          Item::ForceIndents, Item::HeaderMargins, Item::MarginVertical, Item::MarginHorizontal})
    layout.add(item);

  auto& more = catalog[static_cast<size_t>(ReaderDrawerTab::More)];
  if (available.hasDictionary) {
    more.add(Item::Lookup);
    more.add(Item::LookupHistory);
    more.add(Item::HeaderGoTo);
  }
  more.add(Item::SelectChapter);
  more.add(Item::FindInBook);
  more.add(Item::GoToPercent);
  if (available.hasStablePageNumbers) more.add(Item::GoToStablePage);
  if (available.hasFootnotes) more.add(Item::Footnotes);
  if (available.hasPreviousPlace) more.add(Item::PreviousPlace);
  more.add(Item::HeaderReading);
  if (available.hasPicture) more.add(Item::ZoomPicture);
  more.add(Item::AutoPageTurn);
  if (available.buttonDevice && available.globalStatsEnabled && available.bookStatsEnabled)
    more.add(Item::ReadingStats);

  auto& location = catalog[static_cast<size_t>(ReaderDrawerTab::Location)];
  location.add(Item::BookmarkToggle);
  if (available.hasBookmarks) {
    location.add(Item::ViewBookmarks);
    location.add(Item::DeleteBookmarks);
  }
  location.add(Item::SaveClipping);
  if (available.hasClippings) location.add(Item::ViewClippings);
  if (available.buttonDevice) {
    location.add(Item::HeaderShare);
    location.add(Item::SyncProgress);
    location.add(Item::NearbyPositionSync);
    location.add(Item::SendNearbyBook);
  }
  location.add(Item::Screenshot);
  location.add(Item::DisplayQr);

  auto& settings = catalog[static_cast<size_t>(ReaderDrawerTab::Settings)];
  settings.add(Item::StatusBar);
  settings.add(Item::Controls);
  settings.add(Item::BookDictionary);
  settings.add(Item::HeaderBook);
  settings.add(Item::RenderMode);
  settings.add(Item::ToggleCompleted);
  if (available.globalStatsEnabled) settings.add(Item::TrackBookStats);
  if (available.showReadingPaceReset) settings.add(Item::ResetReadingPace);
  settings.add(Item::DeleteCache);
  if (available.globalStatsEnabled && available.bookStatsEnabled) settings.add(Item::DeleteStats);
  settings.add(Item::ResetBookReaderSettings);
  return catalog;
}

// Only pages with rows that change the sample text reserve space for it.
constexpr bool readerDrawerShowsSamplePreview(const ReaderDrawerPane pane, const ReaderDrawerTab tab) {
  return pane == ReaderDrawerPane::ReaderFont ||
         (pane == ReaderDrawerPane::Root && (tab == ReaderDrawerTab::Font || tab == ReaderDrawerTab::Layout));
}

// The next multiple of `step` in the direction of `delta`, kept in range.
constexpr uint8_t readerDrawerStepValue(const int value, const int delta, const int step, const int minimum,
                                        const int maximum) {
  const int next = delta > 0 ? (value / step + 1) * step : ((value + step - 1) / step - 1) * step;
  return static_cast<uint8_t>(next < minimum ? minimum : next > maximum ? maximum : next);
}

constexpr bool shouldRenderReaderDrawerAntiAliasing(const bool previewRendered, const bool textAntiAliasing,
                                                    const bool foregroundBlack) {
  return previewRendered && textAntiAliasing && foregroundBlack;
}

// The 4-row keypad needs more height in landscape than a list.
constexpr bool readerDrawerNeedsTallLandscapeSheet(const ReaderDrawerPane pane) {
  return pane == ReaderDrawerPane::Percent || pane == ReaderDrawerPane::StablePage;
}

constexpr bool readerDrawerNeedsExternalBackdrop(const bool previewDirty, const bool previewModelValid,
                                                 const bool activeFontChanged) {
  return !previewDirty || (!previewModelValid && !activeFontChanged);
}

constexpr bool isReaderDrawerRowFocused(const bool buttonFocusActive, const int16_t selectedIndex,
                                        const int16_t rowIndex) {
  return buttonFocusActive && selectedIndex == rowIndex;
}

struct ReaderDrawerRowWindow {
  int top = 0;
  int count = 0;
};

// The rows on screen. Headings are lower than rows, so the page size depends on where it starts.
// keepVisible: row that must be shown, or -1. heightOf(index) gives a row's height.
template <class HeightOf>
constexpr ReaderDrawerRowWindow readerDrawerRowWindow(const int count, const int available, const int gap, int top,
                                                      const int keepVisible, const HeightOf& heightOf) {
  const auto fitting = [&](const int first) {
    int shown = 0;
    int used = 0;
    for (int i = first; i < count; ++i) {
      used += heightOf(i) + (shown > 0 ? gap : 0);
      if (used > available && shown > 0) break;
      ++shown;
    }
    return shown;
  };
  if (top > count - 1) top = count - 1;
  if (top < 0) top = 0;
  while (top > 0 && top - 1 + fitting(top - 1) >= count) --top;  // no empty space below the last row
  if (keepVisible >= 0 && keepVisible < count) {
    if (keepVisible < top) top = keepVisible;
    while (keepVisible >= top + fitting(top)) ++top;
  }
  return {top, fitting(top)};
}

constexpr int16_t readerDrawerListHeightForRows(const int rows, const int16_t rowHeight, const int16_t rowGap) {
  if (rows <= 0) return 0;
  return static_cast<int16_t>(rows * rowHeight + (rows - 1) * rowGap);
}

struct ReaderDrawerState {
  ReaderDrawerTab tab = ReaderDrawerTab::Font;
  ReaderDrawerPane pane = ReaderDrawerPane::Root;
  int16_t selectedIndex = 0;
  std::array<int16_t, READER_DRAWER_TAB_COUNT> rootTopIndex{};
  int16_t paneTopIndex = 0;
};

inline ReaderDrawerState initialReaderDrawerState(const bool hasTouchHardware) {
  ReaderDrawerState state;
  state.tab = hasTouchHardware ? ReaderDrawerTab::Font : ReaderDrawerTab::More;
  return state;
}

inline void restoreReaderDrawerScroll(ReaderDrawerState& state, const int16_t scrollPosition) {
  if (state.pane == ReaderDrawerPane::Root) {
    state.rootTopIndex[static_cast<size_t>(state.tab)] = scrollPosition;
  } else {
    state.paneTopIndex = scrollPosition;
  }
}

struct ReaderSettingsDraft {
  uint8_t fontFamily = 0;
  uint8_t readerFontPointSize = 0;
  std::array<char, 64> sdFontFamilyName{};
  uint8_t lineHeightPercent = 0;
  uint8_t wordSpacing = 0;
  uint8_t screenMarginVertical = 0;
  uint8_t screenMarginHorizontal = 0;
  uint8_t orientation = 0;
  uint8_t paragraphAlignment = 0;
  uint8_t textAntiAliasing = 0;
  uint8_t focusReadingEnabled = 0;
  uint8_t guideReadingEnabled = 0;
  uint8_t hyphenationEnabled = 0;
  uint8_t publisherPageNumbers = 0;
  uint8_t extraParagraphSpacing = 0;
  uint8_t forceParagraphIndents = 0;
  uint8_t embeddedStyle = 0;
  uint8_t imageRendering = 0;
  uint8_t epubRenderMode = 0;
  uint8_t indexingMethod = 0;
};

inline void restoreReaderDraftFont(ReaderSettingsDraft& draft, const ReaderSettingsDraft& lastGood) {
  draft.fontFamily = lastGood.fontFamily;
  draft.readerFontPointSize = lastGood.readerFontPointSize;
  draft.sdFontFamilyName = lastGood.sdFontFamilyName;
}

enum class ReaderSettingsChangeMask : uint8_t {
  None = 0,
  Preview = 1 << 0,
  Relayout = 1 << 1,
  Orientation = 1 << 2,
  NonLayout = 1 << 3,
};

constexpr ReaderSettingsChangeMask operator|(const ReaderSettingsChangeMask left,
                                             const ReaderSettingsChangeMask right) {
  return static_cast<ReaderSettingsChangeMask>(static_cast<uint8_t>(left) | static_cast<uint8_t>(right));
}

constexpr bool hasReaderSettingsChange(const ReaderSettingsChangeMask mask, const ReaderSettingsChangeMask change) {
  return (static_cast<uint8_t>(mask) & static_cast<uint8_t>(change)) != 0;
}
