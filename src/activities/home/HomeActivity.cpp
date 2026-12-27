#include "HomeActivity.h"
#include "BookActions.h"
#include "components/icons/varaghIcons.h"
#include "components/DeskHome.h"

#include <Bitmap.h>
#include <Epub.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <I18n.h>
#include <LibraryBuilder.h>
#include <LibraryIndexFile.h>
#include <Memory.h>
#include <MemoryBudget.h>
#include <Serialization.h>
#include <SpeedLog.h>
#include <Utf8.h>
#include <Xtc.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "../reader/BookReadingStats.h"
#include "../reader/BookStatsActivity.h"
#include "../reader/BookStatsTracking.h"
#include "../reader/EpubReaderUtils.h"
#include "BookmarkStore.h"
#include "ClippingStore.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "GlobalActions.h"
#include "KOReaderCredentialStore.h"
#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "RecentBookProgress.h"
#include "RecentBooksStore.h"
#include "HighlightsHubActivity.h"
#include "SavedItemsHomeActivity.h"
#include "activities/apps/AppsActivity.h"
#include "components/TouchRegistry.h"
#include "components/UITheme.h"
#include "components/themes/dashboard/DashboardTheme.h"
#include "components/themes/lyra/LyraCarouselTheme.h"
#include "components/themes/minimal/MinimalTheme.h"
#include "fontIds.h"

namespace {
constexpr uint32_t CAROUSEL_CACHE_MAGIC = 0x43434152;  // "CCAR"
// Cached frames contain only carousel artwork. Bump this whenever its
// rendering changes so stale snapshots are rebuilt after OTA.
constexpr uint16_t CAROUSEL_CACHE_VERSION = 6;
constexpr char LEGACY_CAROUSEL_CACHE_PATH[] = "/.crosspoint/home_carousel_cache.bin";
constexpr char CAROUSEL_CACHE_TMP_PATH[] = "/.crosspoint/home_carousel_cache.tmp";
constexpr uint32_t CAROUSEL_FRAME_MIN_FREE_AFTER_ALLOC = 64U * 1024U;
constexpr uint32_t CAROUSEL_FRAME_MIN_MAX_ALLOC_AFTER_ALLOC = 24U * 1024U;
// Same travel the SDK asks of a flick, without its time limit.
constexpr int CAROUSEL_SLOW_DRAG_MIN_PX = 60;
constexpr unsigned long HOME_BOOK_SWAP_LONG_PRESS_MS = 1000;
constexpr int HOME_BOOK_SWAP_RECENT_COUNT = 2;

enum class HomeMenuAction {
  BrowseFiles,
  ContinueReading,
  Library,
  OpdsBrowser,
  ReadingStats,
  Bookmarks,
  Apps,
  FileTransfer,
  Settings,
};

struct HomeMenuEntry {
  const char* label;
  UIIcon icon;
  HomeMenuAction action;
};

struct HomeMenuEntries {
  static constexpr int kCapacity = 10;
  std::array<HomeMenuEntry, kCapacity> entries{};
  int count = 0;

  void push(const HomeMenuEntry& entry) {
    if (count >= kCapacity) return;
    entries[count++] = entry;
  }

  int size() const { return count; }

  const HomeMenuEntry& operator[](int index) const { return entries[index]; }
};

bool containsPoint(const Rect& rect, const int x, const int y) {
  return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
}

struct CarouselCacheHeader {
  uint32_t magic;
  uint16_t version;
  uint16_t frameCount;
  uint32_t frameBufferSize;
  uint64_t keyHash;
  uint16_t screenWidth;
  uint16_t screenHeight;
  uint16_t centerCoverW;
  uint16_t centerCoverH;
  uint16_t sideCoverW;
  uint16_t sideCoverH;
};

uint64_t fnvHash64(const std::string& s) {
  uint64_t hash = 14695981039346656037ull;
  for (char c : s) {
    hash ^= static_cast<uint8_t>(c);
    hash *= 1099511628211ull;
  }
  return hash;
}

bool hasAnyBookStats(const BookReadingStats& stats) {
  return stats.sessionCount > 0 || stats.totalReadingSeconds > 0 || stats.totalPagesTurned > 0 || stats.isCompleted ||
         stats.startDate.isValid() || stats.finishedDate.isValid();
}

bool hasAnyGlobalStats(const GlobalReadingStats& stats) {
  return stats.totalSessions > 0 || stats.totalReadingSeconds > 0 || stats.totalPagesTurned > 0 ||
         stats.completedBooks > 0 || stats.displayLongestReadingStreak() > 0;
}

bool hasHeapForCarouselFrameCache() {
  return ESP.getFreeHeap() >= CAROUSEL_FRAME_MIN_FREE_AFTER_ALLOC &&
         ESP.getMaxAllocHeap() >= CAROUSEL_FRAME_MIN_MAX_ALLOC_AFTER_ALLOC;
}

std::string getRecentBookCachePath(const RecentBook& book) {
  if (FsHelpers::hasEpubExtension(book.path)) {
    return Epub::resolveCachePathForFilePath(book.path, "/.crosspoint");
  }
  if (FsHelpers::hasXtcExtension(book.path)) {
    return "/.crosspoint/xtc_" + std::to_string(std::hash<std::string>{}(book.path));
  }
  if (FsHelpers::hasTxtExtension(book.path) || FsHelpers::hasMarkdownExtension(book.path)) {
    return "/.crosspoint/txt_" + std::to_string(std::hash<std::string>{}(book.path));
  }
  return "";
}

BookReadingStats visibleRecentBookStats(const RecentBook& book, BookReadingStats stats) {
  const std::string cachePath = getRecentBookCachePath(book);
  if (!BookStatsTracking::isEnabled(cachePath)) {
    BookReadingStats paceOnly;
    paceOnly.avgSecondsPerForwardPage = stats.avgSecondsPerForwardPage;
    paceOnly.paceSampleCount = stats.paceSampleCount;
    paceOnly.estimatedTimeLeftSeconds = stats.estimatedTimeLeftSeconds;
    return paceOnly;
  }
  return stats;
}

BookReadingStats loadRecentBookStats(const RecentBook& book) {
  if (!FsHelpers::hasEpubExtension(book.path) && !FsHelpers::hasXtcExtension(book.path)) {
    return BookReadingStats{};
  }

  return visibleRecentBookStats(book, BookReadingStats::load(getRecentBookCachePath(book)));
}

float loadRecentBookProgress(const RecentBook& book) {
  return FsHelpers::hasEpubExtension(book.path) ? RecentBookProgress::loadCachedEpubPercent(book)
                                                : RecentBookProgress::loadPercent(book);
}

std::string loadEpubHighlightedChapterTitle(const RecentBook& book) {
  const std::string cachePath = getRecentBookCachePath(book);
  EpubReaderUtils::Progress progress;
  if (!EpubReaderUtils::readProgressFile("HOME", cachePath + "/progress.bin", progress) &&
      !EpubReaderUtils::readProgressFile("HOME", cachePath + "/progress.bin.bak", progress)) {
    return {};
  }

  // This metadata owner contains several strings and file handles. Keep it off
  // the small activity stack, and never parse/index a book just to paint Home.
  auto metadata = makeUniqueNoThrow<BookMetadataCache>(cachePath);
  if (!metadata) {
    LOG_ERR("HOME", "Cannot allocate chapter metadata");
    return {};
  }
  if (!metadata->load() || progress.spineIndex >= metadata->getSpineCount()) return {};
  const int tocIndex = metadata->getSpineEntry(progress.spineIndex).tocIndex;
  if (tocIndex < 0 || tocIndex >= metadata->getTocCount()) return {};
  return metadata->getTocEntry(tocIndex).title;
}

void updateRecentBookCover(const RecentBook& book) {
  if (!RECENT_BOOKS.updateBook(book.path, book.title, book.author, book.coverBmpPath, book.coverState)) {
    LOG_ERR("HOME", "failed to update recent book metadata: %s", book.path.c_str());
  }
}

void markCoverMissing(RecentBook& book) {
  book.coverBmpPath.clear();
  book.coverState = RecentBook::CoverState::Missing;
  updateRecentBookCover(book);
}

bool hasThumbnailPlaceholder(const std::string& coverBmpPath) {
  return coverBmpPath.find("[WIDTH]") != std::string::npos || coverBmpPath.find("[HEIGHT]") != std::string::npos;
}

std::string getReusableCoverPath(const RecentBook& book) {
  if (FsHelpers::hasEpubExtension(book.path)) {
    return Epub(book.path, "/.crosspoint").getThumbBmpPath();
  }
  if (FsHelpers::hasXtcExtension(book.path)) {
    return Xtc(book.path, "/.crosspoint").getThumbBmpPath();
  }
  return book.coverBmpPath;
}

bool ensureReusableCoverPath(RecentBook& book) {
  if (book.coverState == RecentBook::CoverState::Missing || hasThumbnailPlaceholder(book.coverBmpPath)) {
    return false;
  }

  const std::string reusablePath = getReusableCoverPath(book);
  if (reusablePath.empty() || reusablePath == book.coverBmpPath) {
    return false;
  }

  book.coverBmpPath = reusablePath;
  updateRecentBookCover(book);
  return true;
}

// Home > Highlights opens the categories hub (Favorite Lines, Flashcards, ...,
// and "By Book" for per-book bookmarks and highlights), so it is always shown.
const char* savedItemsLabel(bool /*hasBookmarks*/, bool /*hasClippings*/) { return tr(STR_HIGHLIGHTS_HUB); }

// Books whose cover thumbnail could not be made since power-on. Home still
// retries them after it has painted, but does not hold its first paint behind
// a "Preparing covers" message for a cover that will not come.
constexpr size_t kRememberedCoverFailures = 4;
size_t failedCoverBooks[kRememberedCoverFailures] = {};
size_t failedCoverNext = 0;

void rememberCoverFailure(const RecentBook& book) {
  const size_t hash = std::hash<std::string>{}(book.path);
  for (const size_t known : failedCoverBooks) {
    if (known == hash) return;
  }
  failedCoverBooks[failedCoverNext] = hash;
  failedCoverNext = (failedCoverNext + 1) % kRememberedCoverFailures;
}

bool coverFailedBefore(const RecentBook& book) {
  const size_t hash = std::hash<std::string>{}(book.path);
  for (const size_t known : failedCoverBooks) {
    if (known == hash) return true;
  }
  return false;
}

// A cover that crashes the reader would do so at every start, because Home makes missing covers. The book being
// worked on is kept in memory that outlives the crash, and gets no cover the next time.
RTC_NOINIT_ATTR uint32_t coverInWork;

struct CoverCrashGuard {
  explicit CoverCrashGuard(const RecentBook& book) { coverInWork = std::hash<std::string>{}(book.path); }
  ~CoverCrashGuard() { coverInWork = 0; }
};

bool skipAfterCoverCrash(RecentBook& book) {
  if (coverInWork != static_cast<uint32_t>(std::hash<std::string>{}(book.path))) return false;
  LOG_ERR("HOME", "The cover of %s crashed the reader; it is left out", book.path.c_str());
  coverInWork = 0;
  markCoverMissing(book);
  return true;
}

// VARAGH: the apps work by touch, and on button readers with a button pointer.
bool homeShowsApps() { return true; }

void appendHomeMenuItems(HomeMenuEntries& items, bool hasOpdsServers, bool hasReadingStats, bool hasBookmarks,
                         bool hasClippings) {
  items.push({tr(STR_BROWSE_FILES), Folder, HomeMenuAction::BrowseFiles});
  items.push({tr(STR_LIBRARY), Library, HomeMenuAction::Library});

  if (hasOpdsServers) {
    items.push({tr(STR_OPDS_BROWSER), Opds, HomeMenuAction::OpdsBrowser});
  }
  if (hasReadingStats) {
    items.push({tr(STR_READING_STATS), Chart, HomeMenuAction::ReadingStats});
  }
  items.push({savedItemsLabel(hasBookmarks, hasClippings), BookmarkIcon, HomeMenuAction::Bookmarks});
  if (homeShowsApps()) {
    items.push({tr(STR_APPS), Apps, HomeMenuAction::Apps});
  }

  items.push({tr(STR_FILE_TRANSFER), Transfer, HomeMenuAction::FileTransfer});
  items.push({tr(STR_SETTINGS_TITLE), Settings, HomeMenuAction::Settings});
}

HomeMenuEntries buildHomeMenuItems(bool hasOpdsServers, bool hasReadingStats, bool hasBookmarks, bool hasClippings) {
  HomeMenuEntries items;
  appendHomeMenuItems(items, hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings);
  return items;
}

HomeMenuEntries buildMinimalMenuItems(bool hasOpdsServers, bool hasReadingStats, bool hasBookmarks, bool hasClippings) {
  HomeMenuEntries items;
  items.push({tr(STR_LIBRARY), Library, HomeMenuAction::Library});

  if (hasOpdsServers) {
    items.push({tr(STR_OPDS_BROWSER), Opds, HomeMenuAction::OpdsBrowser});
  }
  items.push({savedItemsLabel(hasBookmarks, hasClippings), BookmarkIcon, HomeMenuAction::Bookmarks});
  if (hasReadingStats) {
    items.push({tr(STR_READING_STATS), Chart, HomeMenuAction::ReadingStats});
  }
  if (homeShowsApps()) {
    items.push({tr(STR_APPS), Apps, HomeMenuAction::Apps});
  }

  items.push({tr(STR_FILE_TRANSFER), Transfer, HomeMenuAction::FileTransfer});
  return items;
}

HomeMenuEntries buildSelectableHomeMenuItems(bool hasOpdsServers, bool hasReadingStats, bool hasBookmarks,
                                             bool hasClippings, bool includeContinueReading) {
  HomeMenuEntries items;
  if (includeContinueReading) {
    items.push({tr(STR_CONTINUE_READING), Book, HomeMenuAction::ContinueReading});
  }
  appendHomeMenuItems(items, hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings);
  return items;
}

HomeMenuAction homeActionForInitialMenuItem(HomeMenuItem item) {
  switch (item) {
    case HomeMenuItem::FILE_BROWSER:
      return HomeMenuAction::BrowseFiles;
    case HomeMenuItem::LIBRARY:
      return HomeMenuAction::Library;
    case HomeMenuItem::OPDS_BROWSER:
      return HomeMenuAction::OpdsBrowser;
    case HomeMenuItem::FILE_TRANSFER:
      return HomeMenuAction::FileTransfer;
    case HomeMenuItem::SETTINGS_MENU:
      return HomeMenuAction::Settings;
    case HomeMenuItem::NONE:
    default:
      return HomeMenuAction::ContinueReading;
  }
}

int findMenuActionIndex(const HomeMenuEntries& items, HomeMenuAction action) {
  for (int i = 0; i < items.size(); ++i) {
    if (items[i].action == action) {
      return i;
    }
  }
  return -1;
}

bool isDeskTheme() {
  return static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::DESK;
}

struct DeskTile {
  HomeMenuAction action;
  const char* label;
  const freeink::Icon* icon;
};

// The tiles chosen in Display > Desk Tiles, without the ones that have nothing to open. Settings is
// always reachable: it takes the last place if it was left out.
std::vector<DeskTile> deskTiles(const HomeMenuEntries& available) {
  std::vector<DeskTile> tiles;
  bool hasSettings = false;
  for (int slot = 0; slot < CrossPointSettings::DESK_TILE_SLOTS; ++slot) {
    DeskTile tile{HomeMenuAction::Settings, nullptr, nullptr};
    switch (SETTINGS.deskTile(slot)) {
      case CrossPointSettings::DESK_FILES:
        tile = {HomeMenuAction::BrowseFiles, tr(STR_DESK_FILES), &icon_v_folder_32};
        break;
      case CrossPointSettings::DESK_LIBRARY:
        tile = {HomeMenuAction::Library, tr(STR_LIBRARY), &icon_v_library_32};
        break;
      case CrossPointSettings::DESK_HIGHLIGHTS:
        tile = {HomeMenuAction::Bookmarks, tr(STR_HIGHLIGHTS_HUB), &icon_v_highlight_32};
        break;
      case CrossPointSettings::DESK_APPS:
        tile = {HomeMenuAction::Apps, tr(STR_APPS), &icon_v_apps_32};
        break;
      case CrossPointSettings::DESK_TRANSFER:
        tile = {HomeMenuAction::FileTransfer, tr(STR_DESK_TRANSFER), &icon_v_transfer_32};
        break;
      case CrossPointSettings::DESK_SETTINGS:
        tile = {HomeMenuAction::Settings, tr(STR_SETTINGS_TITLE), &icon_v_gear_32};
        break;
      case CrossPointSettings::DESK_STATS:
        tile = {HomeMenuAction::ReadingStats, tr(STR_DESK_STATS), &icon_v_stats_32};
        break;
      case CrossPointSettings::DESK_OPDS:
        tile = {HomeMenuAction::OpdsBrowser, "OPDS", &icon_v_radio_tower_32};
        break;
      default:
        continue;
    }
    if (findMenuActionIndex(available, tile.action) < 0) continue;
    hasSettings = hasSettings || tile.action == HomeMenuAction::Settings;
    tiles.push_back(tile);
  }
  if (!hasSettings) {
    if (tiles.size() == CrossPointSettings::DESK_TILE_SLOTS) tiles.pop_back();
    tiles.push_back({HomeMenuAction::Settings, tr(STR_SETTINGS_TITLE), &icon_v_gear_32});
  }
  return tiles;
}

bool isMinimalTheme() {
  return static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::MINIMAL;
}

bool isDashboardTheme() {
  return static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::DASHBOARD;
}

bool usesMinimalHomeInteraction() { return isMinimalTheme() || isDashboardTheme(); }

bool showMinimalHomeButtonHints(const MappedInputManager& mappedInput) { return !mappedInput.hasTouch(); }

bool isAnyFrontButtonPressed(const MappedInputManager& mappedInput) {
  return mappedInput.isFrontButtonPressed(HalGPIO::BTN_BACK) ||
         mappedInput.isFrontButtonPressed(HalGPIO::BTN_CONFIRM) ||
         mappedInput.isFrontButtonPressed(HalGPIO::BTN_LEFT) || mappedInput.isFrontButtonPressed(HalGPIO::BTN_RIGHT);
}

int minimalHomeNavCount(const bool hasCurrentBook) { return hasCurrentBook ? 4 : 3; }

int minimalHomeCoverWidth(int coverHeight) {
  (void)coverHeight;
  return MinimalMetrics::homeCoverImageWidth;
}

int minimalHomeCoverHeight(int coverHeight) {
  (void)coverHeight;
  return MinimalMetrics::homeCoverImageHeight;
}

std::string minimalHomeCoverPath(const RecentBook& book, int coverHeight) {
  if (book.coverBmpPath.empty()) {
    return {};
  }
  if (FsHelpers::hasEpubExtension(book.path)) {
    return Epub(book.path, "/.crosspoint")
        .getAdaptiveThumbBmpPath(minimalHomeCoverWidth(coverHeight), minimalHomeCoverHeight(coverHeight));
  }
  return UITheme::getCoverThumbPath(book.coverBmpPath, minimalHomeCoverWidth(coverHeight),
                                    minimalHomeCoverHeight(coverHeight));
}

int dashboardHomeCoverWidth(int coverHeight) {
  (void)coverHeight;
  return DashboardMetrics::homeCoverImageWidth;
}

int dashboardHomeCoverHeight(int coverHeight) {
  (void)coverHeight;
  return DashboardMetrics::homeCoverImageHeight;
}

std::string dashboardHomeCoverPath(const RecentBook& book, int coverHeight) {
  if (book.coverBmpPath.empty()) {
    return {};
  }
  if (FsHelpers::hasEpubExtension(book.path)) {
    return Epub(book.path, "/.crosspoint")
        .getAdaptiveThumbBmpPath(dashboardHomeCoverWidth(coverHeight), dashboardHomeCoverHeight(coverHeight));
  }
  return UITheme::getCoverThumbPath(book.coverBmpPath, dashboardHomeCoverWidth(coverHeight),
                                    dashboardHomeCoverHeight(coverHeight));
}

void appendCarouselCoverStateToKey(std::string& key, const RecentBook& book) {
  key += book.path;
  key += '\0';
  key += book.title;
  key += '\0';
  key += book.coverBmpPath;
  key += '\0';

  if (book.coverBmpPath.empty()) {
    key += "0:0";
    key += '\0';
    return;
  }

  const std::string centerPath =
      UITheme::getCoverThumbPath(book.coverBmpPath, LyraCarouselTheme::kCenterThumbW, LyraCarouselTheme::kCenterThumbH);
  const std::string sidePath =
      UITheme::getCoverThumbPath(book.coverBmpPath, LyraCarouselTheme::kSideCoverW, LyraCarouselTheme::kSideCoverH);
  key += Storage.exists(centerPath.c_str()) ? '1' : '0';
  key += ':';
  key += Storage.exists(sidePath.c_str()) ? '1' : '0';
  key += '\0';
}

void buildCarouselCacheKey(const std::vector<RecentBook>& recentBooks, std::string& key, uint64_t& keyHash) {
  key.clear();
  key.reserve(512);
  // Artwork includes Dark Mode's image-polarity correction. Progress, stats,
  // headers and menus are drawn live, so reading cannot invalidate this cache.
  key += SETTINGS.screenInverted ? "dark:1" : "dark:0";
  key += '\0';
  for (const auto& book : recentBooks) {
    appendCarouselCoverStateToKey(key, book);
  }
  keyHash = fnvHash64(key);
}

std::string carouselCachePath(int bookIdx) {
  char path[64];
  snprintf(path, sizeof(path), "/.crosspoint/home_carousel_cache_%d.bin", bookIdx);
  return path;
}

void invalidateCarouselDiskCache() {
  for (int i = 0; i < HomeActivity::kMaxCachedBooks; ++i) {
    const std::string path = carouselCachePath(i);
    if (Storage.exists(path.c_str())) Storage.remove(path.c_str());
  }
  if (Storage.exists(LEGACY_CAROUSEL_CACHE_PATH)) Storage.remove(LEGACY_CAROUSEL_CACHE_PATH);
  if (Storage.exists(CAROUSEL_CACHE_TMP_PATH)) Storage.remove(CAROUSEL_CACHE_TMP_PATH);
}

bool isCarouselCacheHeaderValid(const CarouselCacheHeader& header, uint64_t cacheKeyHash, int bookCount,
                                const GfxRenderer& renderer) {
  return header.magic == CAROUSEL_CACHE_MAGIC && header.version == CAROUSEL_CACHE_VERSION &&
         header.keyHash == cacheKeyHash && header.frameCount == bookCount &&
         header.frameBufferSize == renderer.getBufferSize() && header.screenWidth == renderer.getScreenWidth() &&
         header.screenHeight == renderer.getScreenHeight() && header.centerCoverW == LyraCarouselTheme::kCenterThumbW &&
         header.centerCoverH == LyraCarouselTheme::kCenterThumbH &&
         header.sideCoverW == LyraCarouselTheme::kSideCoverW && header.sideCoverH == LyraCarouselTheme::kSideCoverH;
}

bool readCarouselCacheHeader(FsFile& file, CarouselCacheHeader& header) {
  CarouselCacheHeader readHeader{};
  if (!serialization::tryReadPod(file, readHeader)) {
    return false;
  }
  header = readHeader;
  return true;
}

bool hasValidCarouselDiskCache(const std::vector<RecentBook>& recentBooks, const GfxRenderer& renderer, int bookIdx) {
  const int bookCount = static_cast<int>(recentBooks.size());
  if (bookIdx < 0 || bookIdx >= bookCount) return false;

  std::string cacheKey;
  uint64_t cacheKeyHash = 0;
  buildCarouselCacheKey(recentBooks, cacheKey, cacheKeyHash);

  FsFile cacheFile;
  if (!Storage.openFileForRead("HOME", carouselCachePath(bookIdx), cacheFile)) {
    return false;
  }

  CarouselCacheHeader header{};
  const bool readOk = readCarouselCacheHeader(cacheFile, header);
  cacheFile.close();
  return readOk && isCarouselCacheHeaderValid(header, cacheKeyHash, bookCount, renderer);
}

int getVisibleRecentBookCount(const std::vector<RecentBook>& recentBooks) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return std::min(static_cast<int>(recentBooks.size()), metrics.homeRecentBooksCount);
}

int getHomeMenuSelectionOffset(const std::vector<RecentBook>& recentBooks) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return metrics.homeContinueReadingInMenu ? 0 : getVisibleRecentBookCount(recentBooks);
}

}  // namespace

// ---------------------------------------------------------------------------
// Static carousel frame cache — survives HomeActivity re-creation so that
// returning to home (e.g. after settings) doesn't re-read covers from SD.
// Freed explicitly in onSelectBook() before entering the reader.
// ---------------------------------------------------------------------------
namespace {
class CarouselCache {
 public:
  // One frame is 48 KB on current panels. Keep it out of the C3's constrained
  // internal heap whenever PSRAM is available; the owning buffers are static
  // because this cache deliberately survives HomeActivity recreation.
  HeapByteBuffer frameStorage[HomeActivity::kCarouselFrameCount];
  uint8_t* frames[HomeActivity::kCarouselFrameCount] = {};
  int frameBookIdx[HomeActivity::kCarouselFrameCount] = {-1, -1, -1};
  int frameCount = 0;
  int lastCenterIdx = -1;
  std::string key;
  uint64_t keyHash = 0;

  int findFrameSlot(int bookIdx) const {
    for (int i = 0; i < HomeActivity::kCarouselFrameCount; ++i) {
      if (frameBookIdx[i] == bookIdx && frames[i] != nullptr) return i;
    }
    return -1;
  }

  int findEmptySlot() const {
    for (int i = 0; i < HomeActivity::kCarouselFrameCount; ++i) {
      if (frames[i] != nullptr && frameBookIdx[i] < 0) return i;
    }
    return -1;
  }

  void invalidate() {
    for (int i = 0; i < HomeActivity::kCarouselFrameCount; ++i) {
      frameStorage[i].reset();
      frames[i] = nullptr;
      frameBookIdx[i] = -1;
    }
    frameCount = 0;
    lastCenterIdx = -1;
    key.clear();
    keyHash = 0;
  }
};

CarouselCache gCarouselCache;
}  // namespace

static_assert(HomeActivity::kMaxCachedBooks >= LyraCarouselMetrics::values.homeRecentBooksCount,
              "kMaxCachedBooks must cover all carousel slots");
static_assert(HomeActivity::kCarouselFrameCount == 3, "CarouselCache::frameBookIdx initialises three slots");

int HomeActivity::getMenuItemCount() const {
  if (coverGridUi) return static_cast<int>(recentBooks.size()) + coverGridUi->tabCount();
  const auto& metrics = UITheme::getInstance().getMetrics();
  int count = 4;  // File Browser, Library, File transfer, Settings
  if (!metrics.homeContinueReadingInMenu && !recentBooks.empty()) {
    count += getVisibleRecentBookCount();
  } else if (metrics.homeContinueReadingInMenu && !recentBooks.empty()) {
    count++;  // Continue Reading menu item
  }
  if (hasOpdsServers) {
    count++;
  }
  if (hasReadingStats) {
    count++;
  }
  count++;  // Highlights hub is always listed
  if (homeShowsApps()) count++;
  return count;
}

void HomeActivity::loadRecentBooks(int maxBooks) {
  recentBooks.clear();
  const auto& books = RECENT_BOOKS.getBooks();
  recentBooks.reserve(coverGridUi ? maxBooks : std::min(static_cast<int>(books.size()), maxBooks));

  for (const RecentBook& storedBook : books) {
    // Limit to maximum number of recent books
    if (recentBooks.size() >= maxBooks) {
      break;
    }

    RecentBook book = storedBook;
    if (RecentBooksStore::isMissing(book)) {
      continue;
    }

    ensureReusableCoverPath(book);
    recentBooks.push_back(book);
  }
}

void HomeActivity::fillCoverGridFromLibrary() {
  if (recentBooks.size() >= CoverGridHomeUi::MAX_BOOKS) return;

  struct LibraryReader {
    library::LibraryIndexFile index;
    library::ClixRecord record;
  };
  auto reader = makeUniqueNoThrow<LibraryReader>();
  if (!reader) {
    LOG_ERR("HOME", "Cannot allocate library index reader for cover grid");
    return;
  }
  auto& index = reader->index;
  const bool indexOpen = index.open(library::libraryIndexPath());
  const bool needsRefresh = library::libraryIndexNeedsRefresh() || !indexOpen ||
                            index.header().metadataEnabled != static_cast<uint8_t>(SETTINGS.libraryUseMetadata != 0);
  if (needsRefresh) {
    index.close();
    // Home has not painted yet. Give the same visible scan feedback as Library
    // before rebuilding an index for a large SD card.
    {
      RenderLock lock;
      renderer.clearScreen();
      GUI.drawPopup(renderer, tr(STR_LIBRARY_SCANNING));
      renderer.displayBuffer(initialRefreshMode);
      initialRefreshMode = HalDisplay::FAST_REFRESH;
    }
    library::BuildStats stats;
    if (!library::buildLibraryIndex("/", stats, SETTINGS.libraryUseMetadata != 0) ||
        !index.open(library::libraryIndexPath())) {
      LOG_ERR("HOME", "Cannot populate cover grid from library index");
      return;
    }
  }

  for (uint16_t row = 0; row < index.bookCount() && recentBooks.size() < CoverGridHomeUi::MAX_BOOKS; ++row) {
    RecentBook book;
    const uint16_t ordinal = index.ordinalForRow(library::SortOrder::RecentDesc, row);
    if (ordinal == 0xffff || !index.readRecord(ordinal, reader->record) || !index.readPath(reader->record, book.path)) {
      continue;
    }
    if (std::any_of(recentBooks.begin(), recentBooks.end(),
                    [&book](const RecentBook& existing) { return existing.path == book.path; }) ||
        RecentBooksStore::isMissing(book)) {
      continue;
    }
    if (!index.readDisplayText(reader->record, book.title, book.author)) continue;
    recentBooks.push_back(std::move(book));
  }
}

void HomeActivity::loadCoverGridThumbnails() {
  recentsLoading = true;
  bool showingLoading = false;
  Rect popupRect;
  for (size_t i = 0; i < recentBooks.size(); ++i) {
    auto& book = recentBooks[i];
    if (book.coverState == RecentBook::CoverState::Missing || !Storage.exists(book.path.c_str())) continue;
    if (skipAfterCoverCrash(book)) continue;
    const int width = coverGridUi->thumbWidthFor(i);
    const int height = coverGridUi->thumbHeightFor(i);
    if (book.coverBmpPath.empty()) {
      if (FsHelpers::hasEpubExtension(book.path)) {
        auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
        if (epub) book.coverBmpPath = epub->getThumbBmpPath();
      } else if (FsHelpers::hasXtcExtension(book.path)) {
        auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
        if (xtc) book.coverBmpPath = xtc->getThumbBmpPath();
      }
    }
    const std::string thumbPath = UITheme::getCoverThumbPath(book.coverBmpPath, width, height, false);
    if (thumbPath.empty()) continue;
    FsFile thumbFile;
    if (Storage.exists(thumbPath.c_str()) && Storage.openFileForRead("HOME", thumbPath, thumbFile)) {
      Bitmap thumb(thumbFile);
      const bool matches =
          thumb.parseHeaders() == BmpReaderError::Ok && thumb.getWidth() == width && thumb.getHeight() == height;
      thumbFile.close();
      if (matches) continue;
    }
    if (!showingLoading) {
      showingLoading = true;
      popupRect = GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));  // refreshes the screen itself, like the bar
    } else {
      GUI.fillPopupProgress(renderer, popupRect, static_cast<int>(100 * i / std::max<size_t>(1, recentBooks.size())));
    }
    const CoverCrashGuard crashGuard(book);
    if (FsHelpers::hasEpubExtension(book.path)) {
      auto epub = makeUniqueNoThrow<Epub>(book.path, "/.crosspoint");
      if (!epub) {
        LOG_ERR("HOME", "Cannot allocate EPUB for cover grid thumbnail");
        continue;
      }
      if (!epub->generateThumbBmpFromSource(width, height, &renderer, SETTINGS.getReaderFontId())) {
        LOG_ERR("HOME", "Cannot create cover grid thumbnail: %s", book.path.c_str());
      }
    } else if (FsHelpers::hasXtcExtension(book.path)) {
      auto xtc = makeUniqueNoThrow<Xtc>(book.path, "/.crosspoint");
      if (!xtc) {
        LOG_ERR("HOME", "Cannot allocate XTC for cover grid thumbnail");
        continue;
      }
      if (xtc->load()) xtc->generateThumbBmp(static_cast<uint16_t>(width), static_cast<uint16_t>(height));
    }
  }
  recentsLoaded = true;
  recentsLoading = false;
}

void HomeActivity::loadAllBookStats() {
  const auto start = millis();
  const int count = std::min(static_cast<int>(recentBooks.size()), kMaxCachedBooks);
  for (int i = 0; i < count; ++i) {
    cachedBookStats[i] = loadRecentBookStats(recentBooks[i]);
    cachedBookProgress[i] = loadRecentBookProgress(recentBooks[i]);
  }
  bookStatsCached = true;
  LOG_DBG("HOME", "carousel: cached stats/progress for %d book(s) in %lums", count, millis() - start);
}

bool HomeActivity::loadRecentCovers(int coverHeight, const bool checkOnly) {
  const uint32_t coversStartedMs = millis();
  // Thumbnail generation may need a 32 KB contiguous inflate buffer. The Home
  // cover snapshot is only a redraw cache, so release it before ZIP work.
  if (!checkOnly && coverBuffer) {
    freeCoverBuffer();
    coverRendered = false;
  }

  if (!checkOnly) recentsLoading = true;
  bool showingLoading = false;
  uint32_t popupShownMs = 0;
  Rect popupRect;
  // Each panel refresh costs about as long as making half a cover, so the
  // popup is painted once and its bar only moves again on a long wait.
  constexpr uint32_t kPopupRefreshIntervalMs = 2500;
  auto showLoadingProgress = [&](const int value) {
    if (showingLoading && millis() - popupShownMs < kPopupRefreshIntervalMs) return;
    if (!showingLoading) {
      showingLoading = true;
      popupRect = GUI.drawPopup(renderer, tr(STR_PREPARING_COVERS));  // refreshes the screen itself, like the bar
    } else {
      GUI.fillPopupProgress(renderer, popupRect, std::clamp(value, 0, 100));
    }
    popupShownMs = millis();
  };

  const bool isCarouselTheme =
      static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA_CAROUSEL;
  const bool isMinimal = isMinimalTheme();
  const bool isDashboard = isDashboardTheme();
  const size_t recentBookCount = recentBooks.size();
  // Home only loads kMaxCachedBooks recents; fixed storage avoids an aborting std::vector allocation on low heap.
  std::array<char, kMaxCachedBooks> bookUpdated{};
  const int progressIncrement = 90 / static_cast<int>(std::max<size_t>(1, recentBookCount));

  int progress = 0;
  for (size_t bookIdx = 0; bookIdx < recentBooks.size(); ++bookIdx) {
    RecentBook& book = recentBooks[bookIdx];
    if (!Storage.exists(book.path.c_str())) {
      progress++;
      continue;
    }
    if (!skipAfterCoverCrash(book)) ensureReusableCoverPath(book);
    if (!book.coverBmpPath.empty()) {
      if (isCarouselTheme) {
        // For carousel: generate exact-size thumbnails for the center image rect and side slots.
        // Load the source image once even when both sizes are missing.
        const std::string centerPath = UITheme::getCoverThumbPath(book.coverBmpPath, LyraCarouselTheme::kCenterThumbW,
                                                                  LyraCarouselTheme::kCenterThumbH);
        const std::string sidePath = UITheme::getCoverThumbPath(book.coverBmpPath, LyraCarouselTheme::kSideCoverW,
                                                                LyraCarouselTheme::kSideCoverH);
        const bool centerMissing = !Storage.exists(centerPath.c_str());
        const bool sideMissing = !Storage.exists(sidePath.c_str());

        if (checkOnly && (centerMissing || sideMissing) && !coverFailedBefore(book) &&
            (FsHelpers::hasEpubExtension(book.path) || FsHelpers::hasXtcExtension(book.path))) {
          return true;
        }
        if (centerMissing || sideMissing) {
          const CoverCrashGuard crashGuard(book);
          if (FsHelpers::hasEpubExtension(book.path)) {
            Epub epub(book.path, "/.crosspoint");
            showLoadingProgress(10 + progress * progressIncrement);
            if (!epub.load(true, true, Epub::XLocationLoadMode::Skip)) {
              rememberCoverFailure(book);
              LOG_ERR("HOME", "carousel: failed to load EPUB cache for thumb generation: %s", book.path.c_str());
              coverRendered = false;
              requestUpdate();
              progress++;
              continue;
            }
            bool success = true;
            if (centerMissing)
              success = epub.generateThumbBmp(LyraCarouselTheme::kCenterThumbW, LyraCarouselTheme::kCenterThumbH,
                                              &renderer, SETTINGS.getReaderFontId()) &&
                        success;
            if (sideMissing)
              success = epub.generateThumbBmp(LyraCarouselTheme::kSideCoverW, LyraCarouselTheme::kSideCoverH, &renderer,
                                              SETTINGS.getReaderFontId()) &&
                        success;
            if (!success) {
              rememberCoverFailure(book);
              if (!epub.hasCoverImage()) markCoverMissing(book);
            } else if (bookIdx < bookUpdated.size()) {
              bookUpdated[bookIdx] = true;
            }
            coverRendered = false;
            requestUpdate();
          } else if (FsHelpers::hasXtcExtension(book.path)) {
            Xtc xtc(book.path, "/.crosspoint");
            if (xtc.load()) {
              showLoadingProgress(10 + progress * progressIncrement);
              bool success = true;
              if (centerMissing)
                success =
                    xtc.generateThumbBmp(LyraCarouselTheme::kCenterThumbW, LyraCarouselTheme::kCenterThumbH) && success;
              if (sideMissing)
                success =
                    xtc.generateThumbBmp(LyraCarouselTheme::kSideCoverW, LyraCarouselTheme::kSideCoverH) && success;
              if (success) {
                if (bookIdx < bookUpdated.size()) bookUpdated[bookIdx] = true;
              }
              coverRendered = false;
              requestUpdate();
            }
          }
        }
      } else {
        // Non-carousel: generate the active theme's thumbnail size.
        const bool supportsExactHomeThumb =
            FsHelpers::hasEpubExtension(book.path) || FsHelpers::hasXtcExtension(book.path);
        const bool useDashboardThumb = isDashboard && supportsExactHomeThumb;
        const bool useMinimalThumb = isMinimal && supportsExactHomeThumb;
        const bool useExactHomeThumb = useDashboardThumb || useMinimalThumb;
        const std::string coverPath =
            useDashboardThumb ? dashboardHomeCoverPath(book, coverHeight)
                              : (useMinimalThumb ? minimalHomeCoverPath(book, coverHeight)
                                                 : UITheme::getCoverThumbPath(book.coverBmpPath, coverHeight));
        const bool coverMissing = coverPath.empty() || !Storage.exists(coverPath.c_str());
        if (checkOnly && coverMissing && supportsExactHomeThumb && !coverFailedBefore(book)) return true;
        if (coverMissing) {
          const CoverCrashGuard crashGuard(book);
          if (FsHelpers::hasEpubExtension(book.path)) {
            Epub epub(book.path, "/.crosspoint");
            showLoadingProgress(10 + progress * progressIncrement);
            if (!epub.load(true, true, Epub::XLocationLoadMode::Skip)) {
              rememberCoverFailure(book);
              LOG_ERR("HOME", "failed to load EPUB cache for thumb generation: %s", book.path.c_str());
              coverRendered = false;
              requestUpdate();
              progress++;
              continue;
            }
            const bool success =
                useDashboardThumb
                    ? epub.generateAdaptiveThumbBmp(dashboardHomeCoverWidth(coverHeight),
                                                    dashboardHomeCoverHeight(coverHeight), &renderer,
                                                    SETTINGS.getReaderFontId())
                    : (useExactHomeThumb
                           ? epub.generateAdaptiveThumbBmp(minimalHomeCoverWidth(coverHeight),
                                                           minimalHomeCoverHeight(coverHeight), &renderer,
                                                           SETTINGS.getReaderFontId())
                           : epub.generateThumbBmp(0, coverHeight, &renderer, SETTINGS.getReaderFontId()));
            if (!success) {
              rememberCoverFailure(book);
              if (!epub.hasCoverImage()) markCoverMissing(book);
            } else if (bookIdx < bookUpdated.size()) {
              bookUpdated[bookIdx] = true;  // non-carousel path reuses same tracking
            }
            coverRendered = false;
            requestUpdate();
          } else if (FsHelpers::hasXtcExtension(book.path)) {
            Xtc xtc(book.path, "/.crosspoint");
            if (xtc.load()) {
              showLoadingProgress(10 + progress * progressIncrement);
              const bool success =
                  useDashboardThumb
                      ? xtc.generateThumbBmp(static_cast<uint16_t>(dashboardHomeCoverWidth(coverHeight)),
                                             static_cast<uint16_t>(dashboardHomeCoverHeight(coverHeight)))
                      : (useExactHomeThumb
                             ? xtc.generateThumbBmp(static_cast<uint16_t>(minimalHomeCoverWidth(coverHeight)),
                                                    static_cast<uint16_t>(minimalHomeCoverHeight(coverHeight)))
                             : xtc.generateThumbBmp(coverHeight));
              if (success) {
                if (bookIdx < bookUpdated.size()) bookUpdated[bookIdx] = true;
              }
              coverRendered = false;
              requestUpdate();
            }
          }
        }
      }
    }
    progress++;
  }
  if (checkOnly) return false;

  recentsLoaded = true;
  recentsLoading = false;
  {
    int generated = 0;
    for (const char updated : bookUpdated) generated += updated ? 1 : 0;
    // Speed log: cover thumbnails checked and made (a = made, b = recent books).
    SpeedLog::recordNamed("home.covers", millis() - coversStartedMs, generated, static_cast<int32_t>(recentBookCount));
  }

  if (isCarouselTheme && std::any_of(bookUpdated.begin(), bookUpdated.end(), [](char updated) { return updated; })) {
    // A changed cover affects the centre and side artwork in every position.
    // Rebuild only the viewed position; other positions remain lazy.
    invalidateCarouselDiskCache();
    freeCarouselFrames();
    gCarouselCache.invalidate();
    preRenderCarouselFrames();
    requestUpdate();
  }

  // Speed log: Home entry until covers and Carousel frames are all in place.
  SpeedLog::recordNamed("home.ready", millis() - homeEnteredMs, SETTINGS.uiTheme);
  return showingLoading;
}

void HomeActivity::onEnter() {
  Activity::onEnter();
  homeEnteredMs = millis();
  homeFirstFrameLogged = false;

  hasOpdsServers = OPDS_STORE.hasServers();
  if (UITheme::hasCoverGridHome()) {
    coverGridUi = makeUniqueNoThrow<CoverGridHomeUi>(renderer);
    if (!coverGridUi) LOG_ERR("HOME", "Cannot allocate cover grid UI; using standard Home");
  }
  const bool isCarouselTheme =
      static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA_CAROUSEL;

  // Check if any books have bookmarks (directory scan only, no file parsing)
  hasBookmarks = BookmarkStore::hasAnyBookmarks();
  hasClippings = ClippingStore::hasAnyClippings();

  selectorIndex = 0;
  lastCarouselBookIndex = 0;
  carouselDragActive = false;
  carouselNeighboursPending = false;
  coversCheckedBeforePaint = false;
  minimalMenuOpen = false;
  minimalSuppressInitialFrontRelease = usesMinimalHomeInteraction();
  backPressSeen = false;
  minimalMenuIndex = 0;
  minimalHomeNavIndex = -1;
  carouselFramesReady = false;
  carouselWarmupPending = isCarouselTheme;

  const auto& metrics = UITheme::getInstance().getMetrics();
  const int recentBooksToLoad =
      coverGridUi ? CoverGridHomeUi::MAX_BOOKS
                  : std::min(kMaxCachedBooks, std::max(metrics.homeRecentBooksCount, HOME_BOOK_SWAP_RECENT_COUNT));
  RECENT_BOOKS.ensureLoaded();
  loadRecentBooks(recentBooksToLoad);
  gridHasContinueReading = !recentBooks.empty();
  if (coverGridUi) fillCoverGridFromLibrary();

  const auto selectInitialBook = [this, &metrics](const std::string& path) {
    if (path.empty()) {
      return false;
    }

    for (int i = 0; i < static_cast<int>(recentBooks.size()); ++i) {
      if (recentBooks[i].path == path) {
        if (metrics.homeRecentBooksCount == 1 && i > 0 && !coverGridUi) {
          std::rotate(recentBooks.begin(), recentBooks.begin() + i, recentBooks.end());
          selectorIndex = 0;
          lastCarouselBookIndex = 0;
        } else {
          selectorIndex = i;
          lastCarouselBookIndex = i;
        }
        return true;
      }
    }
    return false;
  };

  if (!selectInitialBook(initialBookPath)) {
    selectInitialBook(APP_STATE.openEpubPath);
  }

  globalStats = GlobalReadingStats::load();
  showAllDevicesStats = GlobalReadingStats::hasSyncedStats();
  allDevicesGlobalStats = showAllDevicesStats ? GlobalReadingStats::loadAggregated(globalStats) : globalStats;
  if (isCarouselTheme) {
    loadAllBookStats();
  }
  updateHighlightedBookContext(false);

  if (coverGridUi) {
    coverGridUi->begin(recentBooks, hasOpdsServers, homeShowsApps(), gridHasContinueReading,
                       gridHasContinueReading ? loadRecentBookProgress(recentBooks.front()) : -1.0f);
    // The tab Home was left through is selected again.
    const int base = static_cast<int>(recentBooks.size());
    const auto selectTab = [this, base](const CoverGridHomeUi::Tab tab) {
      const int index = coverGridUi->tabIndexOf(tab);
      if (index >= 0) selectorIndex = base + index;
    };
    switch (initialMenuItem) {
      case HomeMenuItem::FILE_BROWSER:
        selectTab(CoverGridHomeUi::Tab::Files);
        break;
      case HomeMenuItem::LIBRARY:
        selectTab(CoverGridHomeUi::Tab::Library);
        break;
      case HomeMenuItem::OPDS_BROWSER:
        selectTab(CoverGridHomeUi::Tab::Opds);
        break;
      case HomeMenuItem::FILE_TRANSFER:
        selectTab(CoverGridHomeUi::Tab::Transfer);
        break;
      case HomeMenuItem::SETTINGS_MENU:
        selectTab(CoverGridHomeUi::Tab::Settings);
        break;
      case HomeMenuItem::NONE:
        break;
    }
  } else if (initialMenuItem != HomeMenuItem::NONE) {
    const bool includeContinueReading = metrics.homeContinueReadingInMenu && !recentBooks.empty();
    const auto menuItems = buildSelectableHomeMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings,
                                                        includeContinueReading);
    const int menuIndex = findMenuActionIndex(menuItems, homeActionForInitialMenuItem(initialMenuItem));
    if (menuIndex >= 0) {
      selectorIndex = getHomeMenuSelectionOffset(recentBooks) + menuIndex;
    }
  }

  if (isDeskTheme()) {
    selectorIndex = 0;
    if (initialMenuItem != HomeMenuItem::NONE) {
      const auto tiles = deskTiles(buildHomeMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings));
      for (int i = 0; i < static_cast<int>(tiles.size()); ++i) {
        if (tiles[i].action == homeActionForInitialMenuItem(initialMenuItem)) {
          selectorIndex = (recentBooks.empty() ? 0 : 1) + i;
        }
      }
    }
  }

  if (isCarouselTheme && hasValidCarouselDiskCache(recentBooks, renderer, getHighlightedBookIndex())) {
    preRenderCarouselFrames();
  }

  // Speed log: stores, stats and (Carousel) saved frames read before the first paint.
  SpeedLog::recordNamed("home.enter", millis() - homeEnteredMs, SETTINGS.uiTheme);
  requestUpdate();
}

int HomeActivity::getHighlightedBookIndex() const {
  if (recentBooks.empty()) {
    return -1;
  }

  if (coverGridUi) {
    return selectorIndex < static_cast<int>(recentBooks.size()) ? selectorIndex : 0;
  }

  const int visibleBookCount = getVisibleRecentBookCount();
  const int highlightedBookIdx = (selectorIndex < visibleBookCount) ? selectorIndex : lastCarouselBookIndex;
  return std::clamp(highlightedBookIdx, 0, visibleBookCount - 1);
}

int HomeActivity::getVisibleRecentBookCount() const {
  return coverGridUi ? static_cast<int>(recentBooks.size()) : ::getVisibleRecentBookCount(recentBooks);
}

bool HomeActivity::canSwapHomeBook() const {
  return !coverGridUi && UITheme::getInstance().getMetrics().homeRecentBooksCount == 1 && recentBooks.size() > 1;
}

void HomeActivity::showNextRecentBookOnHome() {
  if (!canSwapHomeBook()) {
    return;
  }

  std::rotate(recentBooks.begin(), recentBooks.begin() + 1, recentBooks.end());
  selectorIndex = 0;
  lastCarouselBookIndex = 0;
  bookStatsCached = false;
  updateHighlightedBookContext();
  invalidateCoverCache();
  requestUpdate();
}

std::string HomeActivity::getCurrentBookPath() const {
  const int idx = getHighlightedBookIndex();
  return idx >= 0 ? recentBooks[idx].path : std::string{};
}

std::string HomeActivity::getCurrentBookTitle() const {
  const int idx = getHighlightedBookIndex();
  return idx >= 0 ? recentBooks[idx].title : std::string{};
}

std::unique_ptr<Activity> HomeActivity::createFrontlightReadingStatsActivity() {
  const std::string path = APP_STATE.openEpubPath;
  const bool validEpub = FsHelpers::hasEpubExtension(path) && Storage.exists(path.c_str());
  std::string title = tr(STR_READING_STATS);
  float progress = -1.0f;
  if (validEpub) {
    const auto recent = std::find_if(recentBooks.begin(), recentBooks.end(),
                                     [&path](const RecentBook& book) { return book.path == path; });
    if (recent != recentBooks.end()) {
      title = recent->title;
      progress = RecentBookProgress::loadCachedEpubPercent(*recent);
    } else {
      const size_t slash = path.find_last_of('/');
      title = slash == std::string::npos ? path : path.substr(slash + 1);
    }
  }
  const std::string cachePath = validEpub ? Epub::cachePathForFilePath(path, "/.crosspoint") : std::string{};
  const bool showBookStats = validEpub && BookStatsTracking::isEnabled(cachePath);
  const BookReadingStats bookStats = showBookStats ? BookReadingStats::load(cachePath) : BookReadingStats{};
  if (!SETTINGS.shouldTrackReadingStats()) return {};
  if (!showBookStats) {
    title = tr(STR_READING_STATS);
    progress = -1.0f;
  }
  const GlobalReadingStats deviceStats = GlobalReadingStats::load();
  if (GlobalReadingStats::hasSyncedStats()) {
    return makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, title, showBookStats ? cachePath : std::string{},
                                                bookStats, progress, false, 0, deviceStats,
                                                GlobalReadingStats::loadAggregated(deviceStats));
  }
  return makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, title, showBookStats ? cachePath : std::string{},
                                              bookStats, progress, false, 0, deviceStats);
}

void HomeActivity::onFrontlightPanelClosed() {
  globalStats = GlobalReadingStats::load();
  showAllDevicesStats = GlobalReadingStats::hasSyncedStats();
  allDevicesGlobalStats = showAllDevicesStats ? GlobalReadingStats::loadAggregated(globalStats) : globalStats;
  bookStatsCached = false;
  updateHighlightedBookContext();
  requestUpdate();
}

bool HomeActivity::handleFrontlightPanelResult(const FrontlightPanelResult& result) {
  if (result.bookPath.empty() || result.action == FrontlightPanelAction::None) return false;
  if (result.action != FrontlightPanelAction::SyncProgress &&
      result.action != FrontlightPanelAction::NearbyPositionSync &&
      result.action != FrontlightPanelAction::SendNearbyBook) {
    return false;
  }

  PendingOverlayResume resume;
  resume.origin = PendingOverlayOrigin::Home;
  resume.overlay = PendingOverlayType::FrontlightDrawer;
  resume.selectedIndex = result.state.selectedAction;
  resume.bookPath = result.bookPath;
  resume.returnHomeAfterReaderFlow = result.action == FrontlightPanelAction::NearbyPositionSync;
  if (result.action == FrontlightPanelAction::SyncProgress) {
    if (KOREADER_STORE.hasCredentials()) APP_STATE.setPendingOverlayResume(resume);
    return startGlobalSyncProgress();
  }
  if (result.action == FrontlightPanelAction::NearbyPositionSync) {
    activityManager.goToReaderAndRunMenuAction(result.bookPath,
                                               static_cast<uint8_t>(EpubReaderMenuAction::NEARBY_POSITION_SYNC));
    APP_STATE.setPendingOverlayResume(std::move(resume));
    return true;
  }
  if (!activityManager.goToNearbyBookSend(result.bookPath, false)) return false;
  APP_STATE.setPendingOverlayResume(std::move(resume));
  return true;
}

void HomeActivity::updateHighlightedBookContext(const bool allowChapterTitleRead) {
  currentBookStats = BookReadingStats{};
  currentBookProgressPercent = -1.0f;
  currentBookChapterTitle.clear();

  const int idx = getHighlightedBookIndex();
  const bool useCachedStats = idx >= 0 && bookStatsCached && idx < kMaxCachedBooks;
  if (idx >= 0) {
    const RecentBook& book = recentBooks[idx];
    const bool isEpub = FsHelpers::hasEpubExtension(book.path);
    const bool loadChapterTitle = isDashboardTheme();
    if (useCachedStats) {
      currentBookStats = visibleRecentBookStats(book, cachedBookStats[idx]);
      currentBookProgressPercent = cachedBookProgress[idx];
      if (allowChapterTitleRead && loadChapterTitle && isEpub) {
        currentBookChapterTitle = loadEpubHighlightedChapterTitle(book);
      }
    } else {
      currentBookStats = loadRecentBookStats(book);
      currentBookProgressPercent = loadRecentBookProgress(book);
      if (isEpub && allowChapterTitleRead && loadChapterTitle) {
        currentBookChapterTitle = loadEpubHighlightedChapterTitle(book);
      }
    }
  }

  hasReadingStats =
      SETTINGS.shouldTrackReadingStats() && (hasAnyBookStats(currentBookStats) || hasAnyGlobalStats(globalStats) ||
                                             (showAllDevicesStats && hasAnyGlobalStats(allDevicesGlobalStats)));
}

void HomeActivity::onExit() {
  Activity::onExit();

  coverGridUi.reset();
  freeCoverBuffer();
  gCarouselCache.invalidate();
  freeCarouselFrames();
  carouselWarmupPending = false;
}

bool HomeActivity::storeCoverBuffer() {
  // render() must have already set the cover rect; without it we'd be back to
  // cloning the whole framebuffer.
  if (coverRectW <= 0 || coverRectH <= 0) return false;
  freeCoverBuffer();
  const size_t needed = renderer.getRegionByteSize(coverRectX, coverRectY, coverRectW, coverRectH);
  if (needed == 0) return false;
  if (ESP.getFreeHeap() < needed || ESP.getMaxAllocHeap() < needed) {
    LOG_DBG("HOME", "Skipping cover buffer cache (%zu bytes, free=%u, maxAlloc=%u)", needed, ESP.getFreeHeap(),
            ESP.getMaxAllocHeap());
    return false;
  }
  coverBuffer = static_cast<uint8_t*>(malloc(needed));
  if (!coverBuffer) {
    LOG_ERR("HOME", "OOM: cover buffer (%u bytes)", (unsigned)needed);
    return false;
  }
  coverBufferSize = needed;
  if (!renderer.copyRegionToBuffer(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize)) {
    free(coverBuffer);
    coverBuffer = nullptr;
    coverBufferSize = 0;
    return false;
  }
  coverBufferInverted = SETTINGS.screenInverted != 0;
  return true;
}

bool HomeActivity::restoreCoverBuffer() {
  if (!coverBuffer || coverRectW <= 0 || coverRectH <= 0) return false;
  return renderer.copyBufferToRegion(coverRectX, coverRectY, coverRectW, coverRectH, coverBuffer, coverBufferSize);
}

void HomeActivity::freeCoverBuffer() {
  if (coverBuffer) {
    free(coverBuffer);
    coverBuffer = nullptr;
  }
  coverBufferSize = 0;
  coverBufferStored = false;
}

void HomeActivity::invalidateCoverCache() {
  coverRendered = false;
  freeCoverBuffer();
}

void HomeActivity::invalidatePolarityMismatchedCaches() {
  const bool darkModeEnabled = SETTINGS.screenInverted != 0;
  if (coverBufferStored && coverBufferInverted != darkModeEnabled) {
    invalidateCoverCache();
  }
  if (carouselFramesReady && carouselFramesInverted != darkModeEnabled) {
    freeCarouselFrames();
    gCarouselCache.invalidate();
    carouselWarmupPending = true;
  }
}

void HomeActivity::freeCarouselFrames() {
  // Instance pointers are aliases into the static cache — do not free here.
  for (int i = 0; i < kCarouselFrameCount; ++i) carouselFrames[i] = nullptr;
  carouselFramesReady = false;
}

bool HomeActivity::allocateCarouselFrameSlots(int targetFrameCount) {
  const size_t bufferSize = renderer.getBufferSize();
  const bool usePsram = psramHeapAvailable();
  int frameCount = 0;
  for (int attemptFrameCount = targetFrameCount; attemptFrameCount >= 1; --attemptFrameCount) {
    bool allocFailed = false;
    for (int i = 0; i < attemptFrameCount; ++i) {
      // This is a full framebuffer-sized cache, too large for stack/static
      // storage. PSRAM keeps the X4 Pro reader-exit path from fragmenting its
      // internal heap; C3 continues to use the guarded default heap path.
      auto frame = usePsram ? makePsramByteBufferNoThrow(bufferSize) : makeHeapByteBufferNoThrow(bufferSize);
      if (!frame) {
        LOG_ERR("HOME", "preRenderCarouselFrames: malloc failed for frame %d while allocating %d frame(s)", i,
                attemptFrameCount);
        allocFailed = true;
        break;
      }
      if (!usePsram && !hasHeapForCarouselFrameCache()) {
        LOG_INF("HOME", "carousel: low heap after frame cache alloc (%u free, %u maxAlloc); skipping cache",
                ESP.getFreeHeap(), ESP.getMaxAllocHeap());
        allocFailed = true;
        break;
      }
      gCarouselCache.frameStorage[i] = std::move(frame);
      gCarouselCache.frames[i] = gCarouselCache.frameStorage[i].get();
      gCarouselCache.frameBookIdx[i] = -1;
    }

    if (!allocFailed) {
      frameCount = attemptFrameCount;
      break;
    }

    for (int i = 0; i < attemptFrameCount; ++i) {
      gCarouselCache.frameStorage[i].reset();
      gCarouselCache.frames[i] = nullptr;
      gCarouselCache.frameBookIdx[i] = -1;
    }
  }

  if (frameCount == 0) {
    gCarouselCache.invalidate();
    return false;
  }

  gCarouselCache.frameCount = frameCount;
  LOG_INF("HOME", "carousel: frame cache capacity %d/%d (%s)", frameCount, targetFrameCount,
          usePsram ? "PSRAM" : "internal heap");
  return true;
}

void HomeActivity::renderCarouselFrameToCurrentBuffer(int bookIdx) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  bool coverRendered = false, coverBufferStored = false, bufferRestored = false;
  LyraCarouselTheme::setPreRenderIndex(bookIdx);
  renderer.clearScreen();
  // Snapshot the expensive artwork only. Fresh progress/stats and controls are
  // added after restoring it, without rereading or repainting the covers.
  GUI.drawRecentBookCover(
      renderer, Rect{0, metrics.homeTopPadding, renderer.getScreenWidth(), metrics.homeCoverTileHeight}, recentBooks,
      static_cast<int>(recentBooks.size()), coverRendered, coverBufferStored, bufferRestored, []() { return true; });
}

bool HomeActivity::saveCarouselFrameToDisk(uint64_t cacheKeyHash, int bookCount, int bookIdx, int slotIdx) {
  if (slotIdx < 0 || slotIdx >= kCarouselFrameCount || !carouselFrames[slotIdx] || bookIdx < 0 ||
      bookIdx >= bookCount) {
    return false;
  }
  const std::string cachePath = carouselCachePath(bookIdx);

  Storage.mkdir("/.crosspoint");
  if (Storage.exists(CAROUSEL_CACHE_TMP_PATH)) {
    Storage.remove(CAROUSEL_CACHE_TMP_PATH);
  }

  FsFile file;
  if (!Storage.openFileForWrite("HOME", CAROUSEL_CACHE_TMP_PATH, file)) {
    return false;
  }

  const CarouselCacheHeader header = {
      CAROUSEL_CACHE_MAGIC,
      CAROUSEL_CACHE_VERSION,
      static_cast<uint16_t>(bookCount),
      static_cast<uint32_t>(renderer.getBufferSize()),
      cacheKeyHash,
      static_cast<uint16_t>(renderer.getScreenWidth()),
      static_cast<uint16_t>(renderer.getScreenHeight()),
      static_cast<uint16_t>(LyraCarouselTheme::kCenterThumbW),
      static_cast<uint16_t>(LyraCarouselTheme::kCenterThumbH),
      static_cast<uint16_t>(LyraCarouselTheme::kSideCoverW),
      static_cast<uint16_t>(LyraCarouselTheme::kSideCoverH),
  };
  if (!serialization::tryWritePod(file, header)) {
    file.close();
    Storage.remove(CAROUSEL_CACHE_TMP_PATH);
    LOG_ERR("HOME", "carousel: failed to write SD cache header");
    return false;
  }

  const auto start = millis();
  // One file per position: the viewed one is written here, the others when
  // they are prepared after Home has appeared.
  const bool writeFailed = file.write(carouselFrames[slotIdx], renderer.getBufferSize()) != renderer.getBufferSize();

  const bool syncOk = file.sync();
  file.close();

  if (writeFailed || !syncOk) {
    Storage.remove(CAROUSEL_CACHE_TMP_PATH);
    LOG_ERR("HOME", "carousel: failed to write SD cache snapshot");
    return false;
  }

  if (!Storage.replaceFile(CAROUSEL_CACHE_TMP_PATH, cachePath.c_str())) {
    Storage.remove(CAROUSEL_CACHE_TMP_PATH);
    LOG_ERR("HOME", "carousel: failed to promote SD cache snapshot");
    return false;
  }

  if (Storage.exists(LEGACY_CAROUSEL_CACHE_PATH)) Storage.remove(LEGACY_CAROUSEL_CACHE_PATH);
  LOG_DBG("HOME", "carousel: saved SD artwork for book %d in %lums", bookIdx, millis() - start);
  return true;
}

bool HomeActivity::loadCarouselFrameFromDisk(uint64_t cacheKeyHash, int bookCount, int bookIdx, int slotIdx) {
  if (slotIdx < 0 || slotIdx >= kCarouselFrameCount || !gCarouselCache.frames[slotIdx] || bookIdx < 0 ||
      bookIdx >= bookCount) {
    return false;
  }

  FsFile file;
  if (!Storage.openFileForRead("HOME", carouselCachePath(bookIdx), file)) {
    return false;
  }

  CarouselCacheHeader header{};
  if (!readCarouselCacheHeader(file, header) ||
      !isCarouselCacheHeaderValid(header, cacheKeyHash, bookCount, renderer)) {
    file.close();
    return false;
  }

  const size_t expectedBytes = renderer.getBufferSize();
  size_t totalBytesRead = 0;
  while (totalBytesRead < expectedBytes) {
    const int bytesRead = file.read(gCarouselCache.frames[slotIdx] + totalBytesRead, expectedBytes - totalBytesRead);
    if (bytesRead <= 0) {
      break;
    }
    totalBytesRead += static_cast<size_t>(bytesRead);
  }
  file.close();
  if (totalBytesRead != expectedBytes) {
    LOG_ERR("HOME", "carousel: short read for slot %d (%zu/%zu bytes)", slotIdx, totalBytesRead, expectedBytes);
    return false;
  }

  gCarouselCache.frameBookIdx[slotIdx] = bookIdx;
  carouselFrames[slotIdx] = gCarouselCache.frames[slotIdx];
  return true;
}

int HomeActivity::chooseCarouselEvictionSlot(int centerIdx, int bookCount, std::optional<int> protectedBookIdx) const {
  for (int i = 0; i < kCarouselFrameCount; ++i) {
    if (gCarouselCache.frames[i] && gCarouselCache.frameBookIdx[i] < 0) {
      return i;
    }
  }

  int evictSlot = -1;
  int maxDist = -1;
  for (int i = 0; i < kCarouselFrameCount; ++i) {
    if (!gCarouselCache.frames[i]) continue;
    const int cachedBookIdx = gCarouselCache.frameBookIdx[i];
    if (protectedBookIdx.has_value() && cachedBookIdx == protectedBookIdx.value()) continue;
    const int diff = std::abs(cachedBookIdx - centerIdx);
    const int dist = std::min(diff, bookCount - diff);
    if (dist > maxDist) {
      maxDist = dist;
      evictSlot = i;
    }
  }
  return evictSlot;
}

void HomeActivity::preRenderCarouselFrames() {
  const int bookCount = static_cast<int>(recentBooks.size());
  if (bookCount == 0) return;
  const uint32_t preRenderStartedMs = millis();

  // Build cache key from book paths plus thumb-asset availability so we don't
  // reuse a stale snapshot built before carousel-sized thumbs existed.
  std::string newKey;
  uint64_t newKeyHash = 0;
  buildCarouselCacheKey(recentBooks, newKey, newKeyHash);

  // Cache hit: same books in same order — reuse without any SD reads
  if (newKey == gCarouselCache.key && gCarouselCache.frameCount > 0) {
    for (int i = 0; i < gCarouselCache.frameCount; ++i) carouselFrames[i] = gCarouselCache.frames[i];
    carouselFramesReady = true;
    carouselFramesInverted = SETTINGS.screenInverted != 0;
    carouselNeighboursPending = gCarouselCache.findEmptySlot() >= 0;
    coverRendered = false;
    coverBufferStored = false;
    return;
  }

  // Cache miss: free old cache and re-render
  if (!renderer.getFrameBuffer()) return;
  freeCoverBuffer();  // reclaim 48KB before allocating frames
  gCarouselCache.invalidate();

  // Internal heap cannot spare 48 KB per position; PSRAM can.
  if (!allocateCarouselFrameSlots(psramHeapAvailable() ? std::min(bookCount, kCarouselFrameCount) : 1)) return;

  const int initialBookIdx = getHighlightedBookIndex();
  const bool loaded = loadCarouselFrameFromDisk(newKeyHash, bookCount, initialBookIdx, 0);
  if (!loaded) renderCarouselFrame(initialBookIdx, 0);
  gCarouselCache.lastCenterIdx = initialBookIdx;
  gCarouselCache.key = newKey;
  gCarouselCache.keyHash = newKeyHash;
  carouselFramesReady = true;
  carouselFramesInverted = SETTINGS.screenInverted != 0;
  carouselNeighboursPending = gCarouselCache.frameCount > 1;
  coverRendered = false;
  coverBufferStored = false;
  if (!loaded) saveCarouselFrameToDisk(newKeyHash, bookCount, initialBookIdx, 0);

  // Speed log: the selected book's frame (a = read from SD, b = drawn).
  SpeedLog::recordNamed("home.prerender", millis() - preRenderStartedMs, loaded ? 1 : 0, loaded ? 0 : 1);
}

// Fills the remaining frame slots, nearest position first, so a swipe never
// has to read or draw artwork. Draws into the live framebuffer: the caller
// must repaint the viewed position (and its touch areas) afterwards.
void HomeActivity::warmCarouselNeighbours() {
  carouselNeighboursPending = false;
  const int bookCount = static_cast<int>(recentBooks.size());
  if (!carouselFramesReady || gCarouselCache.keyHash == 0 || bookCount < 2 || !renderer.getFrameBuffer()) return;

  const uint32_t warmStartedMs = millis();
  const int centerIdx = std::clamp(getHighlightedBookIndex(), 0, bookCount - 1);
  int loadedCount = 0;
  int drawnCount = 0;
  for (int step = 1; step < bookCount; ++step) {
    const int offset = (step + 1) / 2;
    const int bookIdx = (centerIdx + ((step & 1) ? offset : bookCount - offset)) % bookCount;
    if (gCarouselCache.findFrameSlot(bookIdx) >= 0) continue;
    const int slotIdx = gCarouselCache.findEmptySlot();
    if (slotIdx < 0) break;
    if (loadCarouselFrameFromDisk(gCarouselCache.keyHash, bookCount, bookIdx, slotIdx)) {
      ++loadedCount;
      continue;
    }
    renderCarouselFrame(bookIdx, slotIdx);
    saveCarouselFrameToDisk(gCarouselCache.keyHash, bookCount, bookIdx, slotIdx);
    ++drawnCount;
  }
  LyraCarouselTheme::setPreRenderIndex(centerIdx);

  // Speed log: the other carousel positions (a = read from SD, b = drawn).
  SpeedLog::recordNamed("home.warm", millis() - warmStartedMs, loadedCount, drawnCount);
}

void HomeActivity::requestQuietPass() {
  quietPassRequested.store(true);
  Activity::requestUpdate();
}

void HomeActivity::requestUpdate(const bool immediate) {
  visibleUpdatePending.store(true);
  Activity::requestUpdate(immediate);
}

RequestUpdateResult HomeActivity::requestUpdateAndWait() {
  visibleUpdatePending.store(true);
  return Activity::requestUpdateAndWait();
}

// Holding a book (finger, or OK with the book selected) opens its menu, as in Files and Library.
bool HomeActivity::handleBookHold() {
  if (recentBooks.empty() || minimalMenuOpen) return false;
  if (bookHoldHandled) {
    if (!mappedInput.isPressed(MappedInputManager::Button::Confirm)) bookHoldHandled = false;
    return true;
  }

  const int bookCount = getVisibleRecentBookCount();
  int held = -1;
  if (coverGridUi) {
#if CROSSINK_APP_CAP_TOUCH
    int x = 0;
    int y = 0;
    if (mappedInput.isScreenTouchLongPress(x, y, SETTINGS.getHoldMs())) {
      const auto* target = coverGridUi->app.interactionAt(static_cast<int16_t>(x), static_cast<int16_t>(y));
      if (target && target->value >= 0 && target->value < bookCount) {
        mappedInput.suppressCurrentTouchContact();
        openBookMenu(target->value, false);
        return true;
      }
    }
#endif
  } else if (mappedInput.wasCoverHeld(held)) {
    openBookMenu(std::clamp(held, 0, static_cast<int>(recentBooks.size()) - 1), false);
    return true;
  }

  // The Minimal look has no selected book for the buttons to hold.
  if (!usesMinimalHomeInteraction() && selectorIndex >= 0 && selectorIndex < bookCount &&
      mappedInput.isPressed(MappedInputManager::Button::Confirm) && mappedInput.getHeldTime() >= SETTINGS.getHoldMs()) {
    bookHoldHandled = true;
    openBookMenu(selectorIndex, true);
    return true;
  }
  return false;
}

void HomeActivity::openBookMenu(const int index, const bool ignoreInitialConfirmRelease) {
  if (index < 0 || index >= static_cast<int>(recentBooks.size())) return;
  BookActions::MenuHost host{renderer, mappedInput,
                             [this](std::unique_ptr<Activity>&& child, ActivityResultHandler handler) {
                               startActivityForResult(
                                   std::move(child), [this, handler = std::move(handler)](const ActivityResult& result) {
                                     {
                                       RenderLock lock;
                                       handler(result);
                                     }
                                     bookHoldHandled = false;
                                     invalidateCoverCache();
                                     requestUpdate();
                                   });
                             },
                             // A book changed: Home is built again from the card.
                             [] { activityManager.goHome(); }};
  BookActions::showMenu(host, recentBooks[index], /*includeRemoveFromRecents=*/true, ignoreInitialConfirmRelease);
}

void HomeActivity::loop() {
  if (quickActionsLongPowerHandled) {
    if (!mappedInput.isPressed(MappedInputManager::Button::Power)) {
      quickActionsLongPowerHandled = false;
    }
    return;
  }

  if (SETTINGS.longPwrBtn == CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS &&
      mappedInput.isPressed(MappedInputManager::Button::Power) &&
      mappedInput.getHeldTime() >= SETTINGS.getPowerButtonLongPressDuration()) {
    quickActionsLongPowerHandled = true;
    handleShortcutAction(CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS);
    return;
  }

  if (quickActionsPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return;

  if (handleBookHold()) return;

  if (liveClockTicker.due(isDeskTheme()) && (SETTINGS.shouldShowClockOutsideReader() || isDeskTheme()) &&
      !quickActionsPopup.isActive()) {
    requestUpdate();  // a fast refresh only moves the clock pixels that changed
  }

  if (coverGridUi) {
    const int touched = coverGridUi->selectedAction(mappedInput);
    if (coverGridUi->app.invalidated()) requestUpdate();
    if (touched >= 0 && touched < getMenuItemCount()) {
      selectorIndex = touched;
      activateCoverGridSelection();
      return;
    }
    if (mappedInput.wasPressed(MappedInputManager::Button::Back)) backPressSeen = true;
    if (mappedInput.wasReleased(MappedInputManager::Button::Back) && backPressSeen && gridHasContinueReading) {
      onSelectBook(recentBooks.front().path);
      return;
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      activateCoverGridSelection();
      return;
    }

    const int bookCount = static_cast<int>(recentBooks.size());
    const int tabCount = coverGridUi->tabCount();
    const auto cycleBand = [this](const int base, const int count, const int dir) {
      if (count <= 0) return;
      const int current = selectorIndex - base;
      selectorIndex =
          base + (current < 0 || current >= count ? (dir > 0 ? 0 : count - 1) : (current + count + dir) % count);
      requestUpdate();
    };
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up}, [&] { cycleBand(0, bookCount, -1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down}, [&] { cycleBand(0, bookCount, 1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left},
                                         [&] { cycleBand(bookCount, tabCount, -1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right},
                                         [&] { cycleBand(bookCount, tabCount, 1); });
    return;
  }

  if (usesMinimalHomeInteraction()) {
    const int pressedFrontButton = mappedInput.getPressedFrontButton();
    const int releasedFrontButton = mappedInput.getReleasedFrontButton();

    if (minimalSuppressInitialFrontRelease) {
      if (releasedFrontButton >= 0) {
        minimalSuppressInitialFrontRelease = false;
        return;
      }
      if (isAnyFrontButtonPressed(mappedInput)) {
        return;
      }
      minimalSuppressInitialFrontRelease = false;
    }

    if (homeBookSwapLongPressHandled) {
      if (releasedFrontButton == HalGPIO::BTN_BACK || !mappedInput.isFrontButtonPressed(HalGPIO::BTN_BACK)) {
        homeBookSwapLongPressHandled = false;
      }
      return;
    }

    if (minimalMenuOpen) {
      const auto menuItems = buildMinimalMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings);
      const int menuCount = static_cast<int>(menuItems.size());
      if (menuCount <= 0) {
        minimalMenuOpen = false;
        minimalHomeNavIndex = -1;
        requestUpdate();
        return;
      }

      if (minimalMenuIndex >= menuCount) {
        minimalMenuIndex = menuCount - 1;
      }

      auto activateMinimalMenuAction = [this, &menuItems]() {
        switch (menuItems[minimalMenuIndex].action) {
          case HomeMenuAction::BrowseFiles:
            onFileBrowserOpen();
            break;
          case HomeMenuAction::Library:
            onLibraryOpen();
            break;
          case HomeMenuAction::OpdsBrowser:
            onOpdsBrowserOpen();
            break;
          case HomeMenuAction::ReadingStats:
            onReadingStatsOpen();
            break;
          case HomeMenuAction::Bookmarks:
            onSavedItemsOpen();
            break;
          case HomeMenuAction::Apps:
            onAppsOpen();
            break;
          case HomeMenuAction::FileTransfer:
            onFileTransferOpen();
            break;
          case HomeMenuAction::ContinueReading:
          case HomeMenuAction::Settings:
            break;
        }
      };

      int touchedMenuIndex = -1;
      if (mappedInput.wasItemTapped(touchedMenuIndex) && touchedMenuIndex >= 0 && touchedMenuIndex < menuCount) {
        minimalMenuIndex = touchedMenuIndex;
        activateMinimalMenuAction();
        return;
      }

      int touchX = 0;
      int touchY = 0;
      if (mappedInput.wasScreenTouchDown(touchX, touchY) &&
          !containsPoint(MinimalTheme::buttonMenuPanelRect(renderer, menuCount), touchX, touchY)) {
        minimalMenuOpen = false;
        minimalHomeNavIndex = -1;
        requestUpdate();
        return;
      }

      buttonNavigator.onPreviousPress([this, menuCount] {
        minimalMenuIndex = ButtonNavigator::previousIndex(minimalMenuIndex, menuCount);
        requestUpdate();
      });
      buttonNavigator.onNextPress([this, menuCount] {
        minimalMenuIndex = ButtonNavigator::nextIndex(minimalMenuIndex, menuCount);
        requestUpdate();
      });
      if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
        minimalMenuOpen = false;
        minimalHomeNavIndex = -1;
        requestUpdate();
        return;
      }
      if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
        activateMinimalMenuAction();
      }
      return;
    }

    switch (mappedInput.wasSwipe()) {
      case MappedInputManager::SwipeDir::Down:
        minimalHomeNavIndex = 2;
        onSettingsOpen();
        return;
      case MappedInputManager::SwipeDir::Right:
        minimalHomeNavIndex = 1;
        onFileBrowserOpen();
        return;
      case MappedInputManager::SwipeDir::Up:
        minimalHomeNavIndex = 0;
        minimalMenuOpen = true;
        minimalMenuIndex = 0;
        requestUpdate();
        return;
      case MappedInputManager::SwipeDir::Left:
        if (mappedInput.hasTouch() && canSwapHomeBook()) {
          showNextRecentBookOnHome();
          return;
        }
        break;
      case MappedInputManager::SwipeDir::None:
        break;
    }

    if (canSwapHomeBook() && mappedInput.isFrontButtonPressed(HalGPIO::BTN_BACK) &&
        mappedInput.getHeldTime() >= HOME_BOOK_SWAP_LONG_PRESS_MS) {
      homeBookSwapLongPressHandled = true;
      showNextRecentBookOnHome();
      return;
    }

    const int homeNavCount = minimalHomeNavCount(!recentBooks.empty());
    if (minimalHomeNavIndex >= homeNavCount) {
      minimalHomeNavIndex = homeNavCount - 1;
    }

    // Touch readers do not show the front-button hints, so retain their
    // existing side-button handling without moving the non-touch hint focus.
    if (mappedInput.hasTouch()) {
      if (mappedInput.wasPressed(MappedInputManager::Button::Up)) {
        minimalHomeNavIndex = minimalHomeNavIndex < 0
                                  ? homeNavCount - 1
                                  : ButtonNavigator::previousIndex(minimalHomeNavIndex, homeNavCount);
        requestUpdate();
        return;
      }
      if (mappedInput.wasPressed(MappedInputManager::Button::Down)) {
        minimalHomeNavIndex =
            minimalHomeNavIndex < 0 ? 0 : ButtonNavigator::nextIndex(minimalHomeNavIndex, homeNavCount);
        requestUpdate();
        return;
      }
    }

    auto activateMinimalHomeNav = [this](int index) {
      switch (index) {
        case 0:
          minimalMenuOpen = true;
          minimalMenuIndex = 0;
          requestUpdate();
          break;
        case 1:
          onFileBrowserOpen();
          break;
        case 2:
          onSettingsOpen();
          break;
        case 3:
          onContinueReading();
          break;
      }
    };

    int touchedHomeNav = -1;
    int touchedBookIndex = -1;
    if (mappedInput.wasItemTapped(touchedHomeNav) && touchedHomeNav >= 0 && touchedHomeNav < homeNavCount) {
      minimalHomeNavIndex = touchedHomeNav;
      activateMinimalHomeNav(minimalHomeNavIndex);
      return;
    }
    if (mappedInput.wasCoverTapped(touchedBookIndex) && touchedBookIndex >= 0 && !recentBooks.empty()) {
      minimalHomeNavIndex = 3;
      onContinueReading();
      return;
    }

    if (releasedFrontButton == HalGPIO::BTN_BACK) {
      minimalHomeNavIndex = 0;
      activateMinimalHomeNav(minimalHomeNavIndex);
      return;
    }
    if (releasedFrontButton == HalGPIO::BTN_CONFIRM) {
      minimalHomeNavIndex = 1;
      activateMinimalHomeNav(minimalHomeNavIndex);
      return;
    }
    if (releasedFrontButton == HalGPIO::BTN_LEFT) {
      minimalHomeNavIndex = 2;
      activateMinimalHomeNav(minimalHomeNavIndex);
      return;
    }
    if (releasedFrontButton == HalGPIO::BTN_RIGHT) {
      if (!recentBooks.empty()) {
        minimalHomeNavIndex = 3;
        activateMinimalHomeNav(minimalHomeNavIndex);
      }
      return;
    }
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      onContinueReading();
      return;
    }
    return;
  }

  const bool isCarousel =
      static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA_CAROUSEL;
  const bool carouselTouchOnly = isCarousel && mappedInput.hasTouchHardware();
  const int previousHighlightedBookIdx = getHighlightedBookIndex();
  const int visibleBookCount = getVisibleRecentBookCount();
  const int carouselMenuItemCount =
      isCarousel
          ? static_cast<int>(buildHomeMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings).size())
          : 0;

  MappedInputManager::SwipeDir carouselSwipe = MappedInputManager::SwipeDir::None;
  int carouselSwipeStartX = 0;
  int carouselSwipeStartY = 0;
  int carouselSwipeEndX = 0;
  int carouselSwipeEndY = 0;
  bool hasCarouselSwipe =
      carouselTouchOnly && mappedInput.wasSwipeWithPoints(carouselSwipe, carouselSwipeStartX, carouselSwipeStartY,
                                                          carouselSwipeEndX, carouselSwipeEndY);
  if (carouselTouchOnly) {
    // The SDK only reports a swipe finished within its flick window. Follow the
    // finger here so an unhurried drag across the covers moves the carousel too.
    int touchX = 0;
    int touchY = 0;
    if (mappedInput.wasScreenTouchDown(touchX, touchY)) {
      carouselDragActive = true;
      carouselDragStartX = carouselDragLastX = touchX;
      carouselDragStartY = carouselDragLastY = touchY;
    } else if (carouselDragActive && mappedInput.isScreenTouchHeld(touchX, touchY)) {
      carouselDragLastX = touchX;
      carouselDragLastY = touchY;
    }
    if (carouselDragActive && mappedInput.wasScreenTouchReleased()) {
      carouselDragActive = false;
      const int dragX = carouselDragLastX - carouselDragStartX;
      const int dragY = carouselDragLastY - carouselDragStartY;
      if (!hasCarouselSwipe && std::abs(dragX) >= CAROUSEL_SLOW_DRAG_MIN_PX && std::abs(dragX) >= 2 * std::abs(dragY)) {
        hasCarouselSwipe = true;
        carouselSwipe = dragX < 0 ? MappedInputManager::SwipeDir::Left : MappedInputManager::SwipeDir::Right;
        carouselSwipeStartX = carouselDragStartX;
        carouselSwipeStartY = carouselDragStartY;
        carouselSwipeEndX = carouselDragLastX;
        carouselSwipeEndY = carouselDragLastY;
      }
    }
  }
  const bool carouselSwipeStartsInMenu =
      hasCarouselSwipe && containsPoint(LyraCarouselTheme::buttonMenuTouchRect(renderer, carouselMenuItemCount),
                                        carouselSwipeStartX, carouselSwipeStartY);

  // A touch swipe can also satisfy the generic Back gesture. Keep it in the
  // carousel path so a left-edge swipe cannot open the selected book instead.
  if (!hasCarouselSwipe && mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    backPressSeen = true;
  }

  // Minimal and Dashboard already returned through their dedicated home
  // interaction path above. On other themes, Back opens the most recent book.
  // Requiring a press observed on Home ignores the stale release that can
  // arrive after Back closed the previous activity.
  if (!carouselTouchOnly && !hasCarouselSwipe && mappedInput.wasReleased(MappedInputManager::Button::Back) &&
      backPressSeen && !recentBooks.empty()) {
    onContinueReading();
    return;
  }

  auto activateHomeMenuAction = [this](const HomeMenuAction action) {
    switch (action) {
      case HomeMenuAction::BrowseFiles:
        onFileBrowserOpen();
        break;
      case HomeMenuAction::ContinueReading:
        onContinueReading();
        break;
      case HomeMenuAction::Library:
        onLibraryOpen();
        break;
      case HomeMenuAction::OpdsBrowser:
        onOpdsBrowserOpen();
        break;
      case HomeMenuAction::ReadingStats:
        onReadingStatsOpen();
        break;
      case HomeMenuAction::Bookmarks:
        onSavedItemsOpen();
        break;
      case HomeMenuAction::Apps:
        onAppsOpen();
        break;
      case HomeMenuAction::FileTransfer:
        onFileTransferOpen();
        break;
      case HomeMenuAction::Settings:
        onSettingsOpen();
        break;
    }
  };

  auto activateSelectedHomeItem = [this, visibleBookCount, &activateHomeMenuAction]() {
    const auto& metrics = UITheme::getInstance().getMetrics();
    if (!metrics.homeContinueReadingInMenu && selectorIndex < visibleBookCount) {
      onSelectBook(recentBooks[selectorIndex].path);
      return;
    }

    auto menuItems = buildSelectableHomeMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings,
                                                  metrics.homeContinueReadingInMenu && !recentBooks.empty());
    const int menuSelectedIndex = selectorIndex - getHomeMenuSelectionOffset(recentBooks);
    if (menuSelectedIndex < 0 || menuSelectedIndex >= static_cast<int>(menuItems.size())) {
      return;
    }

    activateHomeMenuAction(menuItems[menuSelectedIndex].action);
  };

  if (homeBookSwapLongPressHandled) {
    if (!mappedInput.isPressed(MappedInputManager::Button::Back)) {
      homeBookSwapLongPressHandled = false;
    }
    return;
  }

  if (!isCarousel && canSwapHomeBook() && mappedInput.isPressed(MappedInputManager::Button::Back) &&
      mappedInput.getHeldTime() >= HOME_BOOK_SWAP_LONG_PRESS_MS) {
    homeBookSwapLongPressHandled = true;
    showNextRecentBookOnHome();
    return;
  }

  if (static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA &&
      mappedInput.hasTouch() && canSwapHomeBook() && mappedInput.wasSwipe() == MappedInputManager::SwipeDir::Left) {
    showNextRecentBookOnHome();
    return;
  }

  if (isDeskTheme()) {
    const auto tiles = deskTiles(buildHomeMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings));
    const int bookSlot = recentBooks.empty() ? 0 : 1;
    const int total = bookSlot + static_cast<int>(tiles.size());
    int touched = -1;
    if (mappedInput.wasItemTapped(touched) && touched >= 0 && touched < static_cast<int>(tiles.size())) {
      selectorIndex = bookSlot + touched;
      activateHomeMenuAction(tiles[touched].action);
      return;
    }
    if (bookSlot && mappedInput.wasCoverTapped(touched)) {
      onSelectBook(recentBooks[0].path);
      return;
    }
    if (mappedInput.hasTouch() && canSwapHomeBook() && mappedInput.wasSwipe() == MappedInputManager::SwipeDir::Left) {
      showNextRecentBookOnHome();
      return;
    }
    // Left and Right walk through everything; Up and Down jump a row of tiles.
    const auto move = [this, total](const int step) {
      selectorIndex = (selectorIndex + step % total + total) % total;
      requestUpdate();
    };
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left}, [&] { move(-1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right}, [&] { move(1); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Up}, [&] { move(-3); });
    buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Down}, [&] { move(3); });
    if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
      if (selectorIndex < bookSlot) {
        onSelectBook(recentBooks[0].path);
      } else if (selectorIndex - bookSlot < static_cast<int>(tiles.size())) {
        activateHomeMenuAction(tiles[selectorIndex - bookSlot].action);
      }
    }
    return;
  }

  if (isCarousel) {
    const int bookCount = visibleBookCount;
    const int menuItemCount = carouselMenuItemCount;
    bool inCarouselRow = (selectorIndex < bookCount);
    const int menuIdx = inCarouselRow ? 0 : (selectorIndex - bookCount);

    auto handleTouch = [&] {
      int touchedMenuIndex = -1;
      if (mappedInput.wasItemTapped(touchedMenuIndex)) {
        if (touchedMenuIndex < 0 || touchedMenuIndex >= menuItemCount) return false;
        const auto menuItems = buildHomeMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings);
        activateHomeMenuAction(menuItems[touchedMenuIndex].action);
        return true;
      }

      // Covers answer to a finished tap only. Selecting on touch-down moved
      // the carousel before a swipe could be recognised at finger lift, so a
      // swipe that began on a side cover moved it twice.
      int bookIndex = -1;
      if (bookCount > 0 && mappedInput.wasCoverTapped(bookIndex)) {
        bookIndex = std::clamp(bookIndex, 0, bookCount - 1);
        if (inCarouselRow && selectorIndex == bookIndex) {
          activateSelectedHomeItem();
          return true;
        }
        selectorIndex = bookIndex;
        lastCarouselBookIndex = bookIndex;
        invalidateCoverCache();
        updateHighlightedBookContext(false);
        requestUpdate();
        return true;
      }
      return false;
    };

    if (!hasCarouselSwipe && handleTouch()) {
      return;
    }

    auto moveRight = [&]() {
      if (inCarouselRow && bookCount > 0) {
        selectorIndex = (selectorIndex + 1) % bookCount;
        lastCarouselBookIndex = selectorIndex;
      } else if (!inCarouselRow) {
        selectorIndex = bookCount + (menuIdx + 1) % menuItemCount;
      }
      requestUpdate();
    };
    auto moveLeft = [&]() {
      if (inCarouselRow && bookCount > 0) {
        selectorIndex = (selectorIndex + bookCount - 1) % bookCount;
        lastCarouselBookIndex = selectorIndex;
      } else if (!inCarouselRow) {
        selectorIndex = bookCount + (menuIdx + menuItemCount - 1) % menuItemCount;
      }
      requestUpdate();
    };

    bool handledHorizontalNav = false;
    if (hasCarouselSwipe) {
      // A swipe that starts in the icon strip is consumed. It must not select
      // an icon or turn into carousel navigation as it passes through one.
      if (carouselSwipeStartsInMenu) return;

      switch (carouselSwipe) {
        case MappedInputManager::SwipeDir::Left:
        case MappedInputManager::SwipeDir::Right:
          if (bookCount <= 0) return;
          if (!inCarouselRow) {
            selectorIndex = std::clamp(lastCarouselBookIndex, 0, bookCount - 1);
            lastCarouselBookIndex = selectorIndex;
            inCarouselRow = true;
            invalidateCoverCache();
          }
          if (carouselSwipe == MappedInputManager::SwipeDir::Left) {
            moveRight();
          } else {
            moveLeft();
          }
          handledHorizontalNav = true;
          break;
        case MappedInputManager::SwipeDir::None:
        case MappedInputManager::SwipeDir::Up:
        case MappedInputManager::SwipeDir::Down:
          break;
      }
    }

    if (!carouselTouchOnly) {
      if (!handledHorizontalNav && mappedInput.wasPressed(MappedInputManager::Button::Right)) {
        moveRight();
      }
      if (!handledHorizontalNav && mappedInput.wasPressed(MappedInputManager::Button::Left)) {
        moveLeft();
      }
      if (mappedInput.wasPressed(MappedInputManager::Button::Down)) {
        if (inCarouselRow) {
          lastCarouselBookIndex = selectorIndex;
          selectorIndex = bookCount;
          invalidateCoverCache();
        } else {
          selectorIndex = lastCarouselBookIndex;
          invalidateCoverCache();
        }
        requestUpdate();
      }
      if (mappedInput.wasPressed(MappedInputManager::Button::Up)) {
        if (inCarouselRow) {
          lastCarouselBookIndex = selectorIndex;
          selectorIndex = bookCount;
          invalidateCoverCache();
        } else {
          selectorIndex = lastCarouselBookIndex;
          invalidateCoverCache();
        }
        requestUpdate();
      }
    }
  } else {
    const auto& metrics = UITheme::getInstance().getMetrics();
    const auto menuItems = buildSelectableHomeMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings,
                                                        metrics.homeContinueReadingInMenu && !recentBooks.empty());
    // No highlight on touch-down: it costs a screen refresh (~0.5 s) before the next screen can show.
    auto handleTouch = [&] {
      int touchedBookIndex = -1;
      if (mappedInput.wasCoverTapped(touchedBookIndex)) {
        if (touchedBookIndex < 0 || touchedBookIndex >= visibleBookCount) return false;
        selectorIndex = metrics.homeContinueReadingInMenu ? 0 : touchedBookIndex;
        activateSelectedHomeItem();
        return true;
      }

      int touchedMenuIndex = -1;
      if (mappedInput.wasItemTapped(touchedMenuIndex)) {
        if (touchedMenuIndex < 0 || touchedMenuIndex >= static_cast<int>(menuItems.size())) return false;
        selectorIndex = getHomeMenuSelectionOffset(recentBooks) + touchedMenuIndex;
        activateSelectedHomeItem();
        return true;
      }
      return false;
    };

    if (handleTouch()) {
      return;
    }

    const int menuCount = getMenuItemCount();
    buttonNavigator.onNext([this, menuCount] {
      selectorIndex = ButtonNavigator::nextIndex(selectorIndex, menuCount);
      requestUpdate();
    });
    buttonNavigator.onPrevious([this, menuCount] {
      selectorIndex = ButtonNavigator::previousIndex(selectorIndex, menuCount);
      requestUpdate();
    });
  }

  if (getHighlightedBookIndex() != previousHighlightedBookIdx) {
    updateHighlightedBookContext();
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm) && !(isCarousel && mappedInput.hasTouchHardware())) {
    activateSelectedHomeItem();
  }
}

void HomeActivity::activateCoverGridSelection() {
  if (selectorIndex < 0) return;
  if (selectorIndex < static_cast<int>(recentBooks.size())) {
    onSelectBook(recentBooks[selectorIndex].path);
    return;
  }
  const int tab = selectorIndex - static_cast<int>(recentBooks.size());
  if (tab >= coverGridUi->tabCount()) return;
  switch (coverGridUi->tabAt(tab)) {
    case CoverGridHomeUi::Tab::Files:
      onFileBrowserOpen();
      break;
    case CoverGridHomeUi::Tab::Library:
      onLibraryOpen();
      break;
    case CoverGridHomeUi::Tab::Opds:
      onOpdsBrowserOpen();
      break;
    case CoverGridHomeUi::Tab::Apps:
      onAppsOpen();
      break;
    case CoverGridHomeUi::Tab::Transfer:
      onFileTransferOpen();
      break;
    case CoverGridHomeUi::Tab::Settings:
      onSettingsOpen();
      break;
  }
}

bool HomeActivity::handleShortcutAction(const CrossPointSettings::SHORT_PWRBTN action) {
  if (action == CrossPointSettings::SHORT_PWRBTN::FILE_BROWSER) {
    onFileBrowserOpen();
    return true;
  }

  if (action != CrossPointSettings::SHORT_PWRBTN::QUICK_ACTIONS) {
    return false;
  }

  if (quickActionsLongPowerHandled && mappedInput.wasReleased(MappedInputManager::Button::Power)) {
    quickActionsLongPowerHandled = false;
    return true;
  }

  QuickActions::showConfiguredPopup(
      quickActionsPopup, [this] { requestUpdate(); },
      [this](const auto selectedAction) {
        if (selectedAction == CrossPointSettings::SHORT_PWRBTN::FORCE_REFRESH) {
          // OptionPopup has already dismissed itself. Repaint Home before flushing
          // so the full refresh cannot preserve the popup in the panel image.
          initialRefreshMode = HalDisplay::FULL_REFRESH;
          requestUpdate();
          return;
        }
        dispatchShortcutAction(selectedAction);
      },
      [](const auto selectedAction) {
        return isPowerButtonActionAvailableOutsideReader(selectedAction) ||
               selectedAction == CrossPointSettings::SHORT_PWRBTN::FILE_BROWSER;
      });
  return true;
}

void HomeActivity::render(RenderLock&&) {
  // Read both flags up front: a pass is only quiet when nothing has asked for
  // a visible update since the previous one.
  const bool visibleUpdate = visibleUpdatePending.exchange(false);
  const bool quietPass = quietPassRequested.exchange(false) && !visibleUpdate;

  if (quickActionsPopup.processRender(renderer, mappedInput)) {
    return;
  }

  invalidatePolarityMismatchedCaches();

  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();
  const auto displayHomeBuffer = [this, quietPass] {
    // A quiet pass only rebuilds the framebuffer and touch areas; the panel
    // already shows this picture.
    if (quietPass) return;
    renderer.displayBuffer(initialRefreshMode);
    initialRefreshMode = HalDisplay::FAST_REFRESH;
    if (!homeFirstFrameLogged) {
      // Speed log: Home entry to the first frame on the panel (b = 1 from a saved Carousel frame).
      homeFirstFrameLogged = true;
      SpeedLog::recordNamed("home.first", millis() - homeEnteredMs, SETTINGS.uiTheme, carouselFramesReady ? 1 : 0);
    }
  };

  if (!coversCheckedBeforePaint) {
    coversCheckedBeforePaint = true;
    // A theme change or a newly added book leaves cover thumbnails to make.
    // Make them behind one message first, so Home is painted once, complete,
    // instead of placeholders, three progress refreshes and a repaint.
    if (!coverGridUi && !recentBooks.empty() && loadRecentCovers(metrics.homeCoverHeight, /*checkOnly=*/true)) {
      renderer.clearScreen();
      loadRecentCovers(metrics.homeCoverHeight);
      // Its update requests are served by the paint below; what remains for
      // the follow-up pass is the quiet work.
      visibleUpdatePending.store(false);
      requestQuietPass();
    }
  }

  if (isDeskTheme()) {
    renderer.clearScreen();
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.homeTopPadding}, nullptr);
    deskhome::Model model;
    if (!recentBooks.empty()) {
      model.book = &recentBooks[0];
      model.coverPath = recentBooks[0].coverBmpPath.empty()
                            ? std::string{}
                            : UITheme::getCoverThumbPath(recentBooks[0].coverBmpPath, metrics.homeCoverHeight);
      model.percent = currentBookProgressPercent;
    }
    for (const auto& tile :
         deskTiles(buildHomeMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings))) {
      model.tiles.push_back({tile.label, tile.icon});
    }
    // The frame is only for buttons; a finger needs no cursor.
    model.selected = freeink::ui::focusRowsVisible() ? selectorIndex + (model.book ? 0 : 1) : -1;
    deskhome::draw(renderer, model, metrics.topPadding + 36, pageHeight - metrics.buttonHintsHeight - 16);
    const auto labels = mappedInput.mapLabels("", tr(STR_SELECT), tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    firstRenderDone = true;
    displayHomeBuffer();
    return;
  }

  if (coverGridUi) {
    renderer.clearScreen();
    coverGridUi->setSelection(selectorIndex);
    coverGridUi->render();
    if (!firstRenderDone) {
      // VARAGH: the grid only learns the size of its cover slots while it is
      // drawn. Draw it once without showing it, make sure every cover exists
      // in that size, then draw and show the finished Home a single time.
      // Before, Home was painted, painted again unchanged and painted a third
      // time with the covers, and was deaf to touches until the last one.
      firstRenderDone = true;
      coverGridUi->takeThumbHeightsChanged();
      coverGridUi->refreshCoverPaths();
      loadCoverGridThumbnails();
      coverGridUi->refreshCoverPaths();
      renderer.clearScreen();
      coverGridUi->setSelection(selectorIndex);
      coverGridUi->render();
    }
    const auto labels = mappedInput.mapLabels(gridHasContinueReading ? tr(STR_READ) : "", tr(STR_SELECT),
                                              tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
    displayHomeBuffer();

    if (coverGridUi->takeThumbHeightsChanged()) {
      coverGridUi->refreshCoverPaths();
      recentsLoaded = false;
    }
    if (!recentsLoaded && !recentsLoading) {
      loadCoverGridThumbnails();
      coverGridUi->refreshCoverPaths();
      requestUpdate();
    }
    return;
  }

  if (usesMinimalHomeInteraction()) {
    renderer.clearScreen();

    if (minimalMenuOpen) {
      GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.homeTopPadding}, nullptr);
      const auto menuItems = buildMinimalMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings);
      GUI.drawButtonMenu(
          renderer, Rect{0, metrics.homeTopPadding, pageWidth, pageHeight - metrics.homeTopPadding},
          static_cast<int>(menuItems.size()), freeink::ui::focusRowsVisible() ? minimalMenuIndex : -1,
          [&menuItems](int index) { return menuItems[index].label; },
          [&menuItems](int index) { return menuItems[index].icon; });
      if (showMinimalHomeButtonHints(mappedInput)) {
        const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), tr(STR_SELECT),
                                                  tr(STR_DIR_UP), tr(STR_DIR_DOWN));
        GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
      }
      displayHomeBuffer();
      return;
    }

    bool bufferRestored = coverBufferStored && restoreCoverBuffer();
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.homeTopPadding}, nullptr);

    coverRectX = 0;
    coverRectY = metrics.homeTopPadding;
    coverRectW = pageWidth;
    coverRectH = metrics.homeCoverTileHeight;

    GUI.drawRecentBookCover(renderer, Rect{0, metrics.homeTopPadding, pageWidth, metrics.homeCoverTileHeight},
                            recentBooks, selectorIndex, coverRendered, coverBufferStored, bufferRestored,
                            std::bind(&HomeActivity::storeCoverBuffer, this),
                            (isDashboardTheme() || hasAnyBookStats(currentBookStats)) ? &currentBookStats : nullptr,
                            currentBookProgressPercent, &globalStats, currentBookChapterTitle.c_str());

    const int homeNavCount = minimalHomeNavCount(!recentBooks.empty());
    if (minimalHomeNavIndex >= homeNavCount) {
      minimalHomeNavIndex = homeNavCount - 1;
    }
    if (showMinimalHomeButtonHints(mappedInput)) {
      MinimalTheme::setHomeButtonHintSelection(minimalHomeNavIndex);
      GUI.drawButtonHints(renderer, tr(STR_MENU), tr(STR_BROWSE), tr(STR_SETTINGS_SHORT),
                          recentBooks.empty() ? "" : tr(STR_READ));
    }

    displayHomeBuffer();

    // The panel shows Home now, so the cover check can follow directly; a
    // second pass only repeated the same refresh and held up the first touch.
    firstRenderDone = true;
    if (!recentsLoaded && !recentsLoading) {
      recentsLoading = true;
      loadRecentCovers(metrics.homeCoverHeight);
    }
    return;
  }

  // Fast path: restore artwork and draw current progress and controls.
  if (carouselFramesReady) {
    if (quietPass && carouselNeighboursPending) {
      warmCarouselNeighbours();
      // Drawing those positions registered their touch areas; start over so
      // only the viewed position's areas are published.
      TouchRegistry::getInstance().beginFrame();
    }
    uint8_t* frameBuffer = renderer.getFrameBuffer();
    const int bookCount = static_cast<int>(recentBooks.size());
    const bool inCarouselRow = (selectorIndex < bookCount);
    const int centerIdx = inCarouselRow ? selectorIndex : lastCarouselBookIndex;
    int slotIdx = gCarouselCache.findFrameSlot(centerIdx);
    bool saveViewedFrame = false;

    if (frameBuffer && slotIdx < 0 && gCarouselCache.keyHash != 0 && bookCount > 0) {
      const int evictSlot = chooseCarouselEvictionSlot(centerIdx, bookCount);
      if (evictSlot >= 0) {
        if (!loadCarouselFrameFromDisk(gCarouselCache.keyHash, bookCount, centerIdx, evictSlot)) {
          renderCarouselFrame(centerIdx, evictSlot);
          saveViewedFrame = true;
        }
        slotIdx = evictSlot;
      }
    }

    if (frameBuffer && slotIdx >= 0 && carouselFrames[slotIdx]) {
      memcpy(frameBuffer, carouselFrames[slotIdx], renderer.getBufferSize());
      LyraCarouselTheme::setPreRenderIndex(centerIdx);

      // The snapshot contains artwork only; all changing UI uses current state.
      const Rect coverRect{0, metrics.homeTopPadding, pageWidth, metrics.homeCoverTileHeight};
      const auto& carouselTheme = static_cast<const LyraCarouselTheme&>(GUI);
      GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.homeTopPadding}, nullptr);
      GUI.drawCarouselBorder(renderer, coverRect, recentBooks, centerIdx, inCarouselRow);
      carouselTheme.drawReadingProgress(renderer, coverRect, recentBooks,
                                        hasAnyBookStats(currentBookStats) ? &currentBookStats : nullptr,
                                        currentBookProgressPercent);
      const auto menuItems = buildHomeMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings);
      const int menuHighlightIndex = mappedInput.hasTouchHardware()
                                         ? -1
                                         : (inCarouselRow ? -1 : selectorIndex - static_cast<int>(recentBooks.size()));
      GUI.drawButtonMenu(
          renderer, Rect{}, static_cast<int>(menuItems.size()), menuHighlightIndex,
          [&menuItems](int index) { return menuItems[index].label; },
          [&menuItems](int index) { return menuItems[index].icon; });
      const auto labels = mappedInput.mapLabels(tr(STR_READ), tr(STR_SELECT), tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT));
      GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

      displayHomeBuffer();
      if (saveViewedFrame) saveCarouselFrameToDisk(gCarouselCache.keyHash, bookCount, centerIdx, slotIdx);
      firstRenderDone = true;
      if (!recentsLoaded && !recentsLoading) {
        recentsLoading = true;
        loadRecentCovers(metrics.homeCoverHeight);
      }
      if (recentsLoaded && carouselNeighboursPending) requestQuietPass();
      return;
    }
  }

  renderer.clearScreen();
  bool bufferRestored = coverBufferStored && restoreCoverBuffer();

  auto menuItems = buildSelectableHomeMenuItems(hasOpdsServers, hasReadingStats, hasBookmarks, hasClippings,
                                                metrics.homeContinueReadingInMenu && !recentBooks.empty());
  int homeCoverTileHeight = metrics.homeCoverTileHeight;
  if (SETTINGS.uiTheme == CrossPointSettings::UI_THEME::CLASSIC) {
    // Keep the four always-present actions clear of the button-hint strip on
    // shorter displays; any optional actions paginate below them.
    const int menuRows = std::min(4, static_cast<int>(menuItems.size()));
    const int requiredMenuHeight =
        metrics.verticalSpacing + menuRows * metrics.menuRowHeight + std::max(0, menuRows - 1) * metrics.menuSpacing;
    const int maxCoverHeight = pageHeight - metrics.buttonHintsHeight - metrics.homeTopPadding -
                               metrics.homeMenuTopOffset - requiredMenuHeight;
    homeCoverTileHeight = std::clamp(maxCoverHeight, 0, metrics.homeCoverTileHeight);
  }

  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.homeTopPadding},
                 metrics.homeContinueReadingInMenu && !recentBooks.empty() ? recentBooks[0].title.c_str() : nullptr);

  // Record the tile rect so storeCoverBuffer (called from the theme) knows
  // which sub-region of the framebuffer to snapshot. ~16 KB in Portrait
  // instead of the 48 KB full framebuffer the previous bind captured.
  coverRectX = 0;
  coverRectY = metrics.homeTopPadding;
  coverRectW = pageWidth;
  coverRectH = homeCoverTileHeight;

  GUI.drawRecentBookCover(renderer, Rect{0, metrics.homeTopPadding, pageWidth, homeCoverTileHeight}, recentBooks,
                          // The carousel needs the index to choose the centre book.
                          freeink::ui::focusRowsVisible() || static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) ==
                                                                 CrossPointSettings::UI_THEME::LYRA_CAROUSEL
                              ? selectorIndex
                              : -1,
                          coverRendered, coverBufferStored, bufferRestored,
                          std::bind(&HomeActivity::storeCoverBuffer, this),
                          hasAnyBookStats(currentBookStats) ? &currentBookStats : nullptr, currentBookProgressPercent);

  const int menuStartY = metrics.homeTopPadding + homeCoverTileHeight + metrics.homeMenuTopOffset;
  const int menuEndY = pageHeight - metrics.buttonHintsHeight;
  const int menuHeight = std::max(0, menuEndY - menuStartY);

  const bool isCarouselTheme =
      static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA_CAROUSEL;
  const int menuSelectedIndex = !freeink::ui::focusRowsVisible()
                                    ? -1
                                    : selectorIndex - getHomeMenuSelectionOffset(recentBooks);
  GUI.drawButtonMenu(
      renderer, Rect{0, menuStartY, pageWidth, menuHeight}, static_cast<int>(menuItems.size()), menuSelectedIndex,
      [&menuItems](int index) { return menuItems[index].label; },
      [&menuItems](int index) { return menuItems[index].icon; });

  const char* readLabel = recentBooks.empty() ? "" : tr(STR_READ);
  const auto labels = isCarouselTheme
                          ? mappedInput.mapLabels(readLabel, tr(STR_SELECT), tr(STR_DIR_LEFT), tr(STR_DIR_RIGHT))
                          : mappedInput.mapLabels(readLabel, tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  displayHomeBuffer();

  firstRenderDone = true;
  if (!recentsLoaded && !recentsLoading) {
    recentsLoading = true;
    loadRecentCovers(metrics.homeCoverHeight);
  }

  if (carouselWarmupPending && !carouselFramesReady) {
    // Resolve any missing cover thumbs first, then warm the carousel snapshot.
    // Cover generation needs more contiguous heap than the frame cache path.
    carouselWarmupPending = false;
    preRenderCarouselFrames();
    // The panel already shows this position. The quiet pass rebuilds the
    // framebuffer and touch areas from the snapshot and warms the other ones.
    if (carouselFramesReady) requestQuietPass();
  }
}

void HomeActivity::renderCarouselFrame(int bookIdx, int slotIdx) {
  if (slotIdx < 0 || slotIdx >= kCarouselFrameCount) {
    LOG_ERR("HOME", "carousel: invalid frame slot %d", slotIdx);
    return;
  }
  uint8_t* frameBuffer = renderer.getFrameBuffer();
  if (!frameBuffer || !gCarouselCache.frames[slotIdx]) return;
  const uint32_t frameStartedMs = millis();
  renderCarouselFrameToCurrentBuffer(bookIdx);
  SpeedLog::recordNamed("home.frame", millis() - frameStartedMs, bookIdx);

  memcpy(gCarouselCache.frames[slotIdx], frameBuffer, renderer.getBufferSize());
  gCarouselCache.frameBookIdx[slotIdx] = bookIdx;
  carouselFrames[slotIdx] = gCarouselCache.frames[slotIdx];
}

void HomeActivity::onSelectBook(const std::string& path) {
  // renderCarouselFrame() uses the same static cache on the render task. Hold
  // its lock while invalidating so a book selection cannot free a destination
  // buffer midway through the snapshot copy.
  {
    RenderLock lock;
    gCarouselCache.invalidate();
    freeCarouselFrames();
  }
  if (Storage.exists(CAROUSEL_CACHE_TMP_PATH)) {
    Storage.remove(CAROUSEL_CACHE_TMP_PATH);
  }
  activityManager.goToReader(path);
}

void HomeActivity::onFileBrowserOpen() { activityManager.goToFileBrowser(); }

void HomeActivity::onContinueReading() {
  if (recentBooks.empty()) return;

  const bool isCarousel =
      static_cast<CrossPointSettings::UI_THEME>(SETTINGS.uiTheme) == CrossPointSettings::UI_THEME::LYRA_CAROUSEL;
  const int bookIndex = isCarousel ? getHighlightedBookIndex() : 0;
  if (bookIndex >= 0 && bookIndex < static_cast<int>(recentBooks.size())) {
    onSelectBook(recentBooks[bookIndex].path);
  }
}

void HomeActivity::onLibraryOpen() { activityManager.goToLibrary(); }

void HomeActivity::onSettingsOpen() { activityManager.goToSettings(); }

void HomeActivity::onFileTransferOpen() { activityManager.goToFileTransfer(); }

void HomeActivity::onOpdsBrowserOpen() { activityManager.goToBrowser(); }

void HomeActivity::onReadingStatsOpen() {
  if (!SETTINGS.shouldTrackReadingStats()) return;
  const int highlightedBookIdx = getHighlightedBookIndex();
  std::string bookTitle =
      highlightedBookIdx >= 0 ? recentBooks[highlightedBookIdx].title : std::string(tr(STR_READING_STATS));
  const bool hasBookStats =
      highlightedBookIdx >= 0 && (FsHelpers::hasEpubExtension(recentBooks[highlightedBookIdx].path) ||
                                  FsHelpers::hasXtcExtension(recentBooks[highlightedBookIdx].path));
  std::string cachePath = hasBookStats ? getRecentBookCachePath(recentBooks[highlightedBookIdx]) : std::string{};
  const bool showBookStats = !cachePath.empty() && BookStatsTracking::isBookEnabled(cachePath);
  if (!showBookStats) {
    cachePath.clear();
    bookTitle = tr(STR_READING_STATS);
  }
  const BookReadingStats displayBookStats = showBookStats ? currentBookStats : BookReadingStats{};
  const float progress = showBookStats ? currentBookProgressPercent : -1.0f;
  if (showAllDevicesStats) {
    startActivityForResult(
        std::make_unique<BookStatsActivity>(renderer, mappedInput, bookTitle, cachePath, displayBookStats, progress,
                                            false, 0, globalStats, allDevicesGlobalStats, true),
        [this](const ActivityResult& result) {
          mappedInput.suppressNextConfirmRelease();
          const auto* statsResult = std::get_if<ReadingStatsResult>(&result.data);
          if (statsResult && statsResult->changed) {
            globalStats = GlobalReadingStats::load();
            showAllDevicesStats = GlobalReadingStats::hasSyncedStats();
            allDevicesGlobalStats = showAllDevicesStats ? GlobalReadingStats::loadAggregated(globalStats) : globalStats;
            bookStatsCached = false;
            updateHighlightedBookContext();
          }
          requestUpdate();
        });
  } else {
    startActivityForResult(std::make_unique<BookStatsActivity>(renderer, mappedInput, bookTitle, cachePath,
                                                               displayBookStats, progress, false, 0, globalStats, true),
                           [this](const ActivityResult& result) {
                             mappedInput.suppressNextConfirmRelease();
                             const auto* statsResult = std::get_if<ReadingStatsResult>(&result.data);
                             if (statsResult && statsResult->changed) {
                               globalStats = GlobalReadingStats::load();
                               showAllDevicesStats = GlobalReadingStats::hasSyncedStats();
                               allDevicesGlobalStats =
                                   showAllDevicesStats ? GlobalReadingStats::loadAggregated(globalStats) : globalStats;
                               bookStatsCached = false;
                               updateHighlightedBookContext();
                             }
                             requestUpdate();
                           });
  }
}

void HomeActivity::onSavedItemsOpen() {
  startActivityForResult(std::make_unique<HighlightsHubActivity>(renderer, mappedInput),
                         [this](const ActivityResult&) { requestUpdate(); });
}

void HomeActivity::onAppsOpen() {
  startActivityForResult(std::make_unique<AppsActivity>(renderer, mappedInput),
                         [this](const ActivityResult&) { requestUpdate(); });
}
