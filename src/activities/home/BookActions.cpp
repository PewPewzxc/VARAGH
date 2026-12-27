#include "BookActions.h"

#include <Epub.h>
#include <Epub/EpubRenderMode.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#include <Xtc.h>

#include <LibraryBuilder.h>
#include <cstdio>

#include "../util/ConfirmationActivity.h"
#include "../util/OptionSelectionActivity.h"
#include "activities/ActivityManager.h"
#include "BookmarkStore.h"
#include "ClippingStore.h"
#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "RecentBookProgress.h"
#include "RecentBooksStore.h"
#include "activities/home/BookRatingActivity.h"
#include "activities/reader/BookReadingStats.h"
#include "activities/reader/BookStatsActivity.h"
#include "activities/reader/BookStatsTracking.h"
#include "activities/reader/EpubReaderActivity.h"
#include "activities/reader/GlobalReadingStats.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/BookCacheUtils.h"
#include "util/BookMoveUtils.h"
#include "util/BookRatingText.h"
#include "util/BookRatings.h"

namespace BookActions {
namespace {

bool hasReadingStats(const std::string& path) {
  return FsHelpers::hasEpubExtension(path) || FsHelpers::hasXtcExtension(path);
}

std::string bookStatsCachePath(const std::string& path) {
  if (FsHelpers::hasEpubExtension(path)) {
    return Epub(path, "/.crosspoint").getCachePath();
  }
  if (FsHelpers::hasXtcExtension(path)) {
    return Xtc(path, "/.crosspoint").getCachePath();
  }
  return "";
}

}  // namespace

std::vector<FileBrowserActionActivity::MenuItem> buildBookActionItems(const std::string& fullPath,
                                                                      const bool includeRemoveFromRecents) {
  std::vector<FileBrowserActionActivity::MenuItem> items;
  items.reserve(includeRemoveFromRecents ? 10 : 9);
  // VARAGH: a book's rating leads its menu, with its stars in the row.
  if (FsHelpers::hasEpubExtension(fullPath) || FsHelpers::hasXtcExtension(fullPath)) {
    const uint8_t rating = BookRatings::get(fullPath);
    items.push_back({FileBrowserAction::Rate, StrId::STR_RATING, std::nullopt,
                     rating == 0 ? std::string(tr(STR_NOT_RATED)) : bookrating::stars(rating)});
  }
  items.push_back({FileBrowserAction::Delete, StrId::STR_DELETE});
  if (hasClearableBookCache(fullPath)) {
    items.push_back({FileBrowserAction::DeleteCache, StrId::STR_DELETE_CACHE});
  }
  if (FsHelpers::hasEpubExtension(fullPath)) {
    items.push_back({FileBrowserAction::EpubRenderMode, StrId::STR_EPUB_RENDER_MODE});
    items.push_back({FileBrowserAction::ResetReaderSettings, StrId::STR_RESET_BOOK_READER_SETTINGS});
  }
  if (hasReadingStats(fullPath)) {
    if (SETTINGS.shouldTrackReadingStats()) {
      const bool bookEnabled = isBookStatsTrackingEnabled(fullPath);
      items.push_back({FileBrowserAction::ToggleBookStatsTracking, StrId::STR_TRACK_READING_STATS,
                       bookEnabled ? StrId::STR_STATE_ON : StrId::STR_STATE_OFF});
      if (bookEnabled) {
        items.push_back({FileBrowserAction::ReadingStats, StrId::STR_READING_STATS});
        items.push_back({FileBrowserAction::DeleteStats, StrId::STR_DELETE_BOOK_STATS});
      }
    }
    items.push_back({FileBrowserAction::ToggleCompleted,
                     isBookCompleted(fullPath) ? StrId::STR_MARK_UNFINISHED : StrId::STR_MARK_FINISHED});
  }
  if (includeRemoveFromRecents) {
    items.push_back({FileBrowserAction::RemoveFromRecents, StrId::STR_REMOVE_FROM_RECENTS_ACTION});
  }
  return items;
}

bool hasClearableBookCache(const std::string& path) {
  return FsHelpers::hasEpubExtension(path) || FsHelpers::hasXtcExtension(path);
}

bool canSendNearby(const std::string& path) {
  return FsHelpers::hasEpubExtension(path) || FsHelpers::hasTxtExtension(path) || FsHelpers::hasXtcExtension(path) ||
         FsHelpers::hasPngExtension(path) || FsHelpers::hasBmpExtension(path);
}

void clearFileMetadata(const std::string& fullPath) {
  if (FsHelpers::hasEpubExtension(fullPath)) {
    Epub(fullPath, "/.crosspoint").clearCache();
    BookmarkStore::deleteForFilePath(fullPath, "epub");
    ClippingStore::deleteForFilePath(fullPath, "epub");
  } else if (FsHelpers::hasXtcExtension(fullPath)) {
    BookmarkStore::deleteForFilePath(fullPath, "xtc");
  } else if (FsHelpers::hasTxtExtension(fullPath) || FsHelpers::hasMarkdownExtension(fullPath)) {
    BookmarkStore::deleteForFilePath(fullPath, "txt");
  }
}

bool clearBookCache(const std::string& fullPath) {
  if (FsHelpers::hasEpubExtension(fullPath) || FsHelpers::hasXtcExtension(fullPath)) {
    return clearBookCachePreservingUserState(fullPath);
  }
  return false;
}

bool deleteBookStats(const std::string& fullPath) {
  const std::string cachePath = bookStatsCachePath(fullPath);
  if (cachePath.empty()) {
    return false;
  }
  return BookReadingStats::remove(cachePath);
}

std::unique_ptr<Activity> createReadingStatsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                     const std::string& fullPath, const std::string& title) {
  const std::string cachePath = bookStatsCachePath(fullPath);
  if (cachePath.empty() || !BookStatsTracking::isEnabled(cachePath)) {
    LOG_ERR("BookActions", "No reading stats for: %s", fullPath.c_str());
    return {};
  }
  if (!Storage.exists(cachePath.c_str()) && !Storage.mkdir(cachePath.c_str())) {
    LOG_ERR("BookActions", "Could not create stats cache for: %s", fullPath.c_str());
    return {};
  }

  const RecentBook book{fullPath, title, {}, {}};
  const float progress = FsHelpers::hasEpubExtension(fullPath) ? RecentBookProgress::loadCachedEpubPercent(book)
                                                               : RecentBookProgress::loadPercent(book);
  const BookReadingStats stats = BookReadingStats::load(cachePath);
  const GlobalReadingStats global = GlobalReadingStats::load();
  auto activity = GlobalReadingStats::hasSyncedStats()
                      ? makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, title, cachePath, stats, progress,
                                                             false, 0, global,
                                                             GlobalReadingStats::loadAggregated(global))
                      : makeUniqueNoThrow<BookStatsActivity>(renderer, mappedInput, title, cachePath, stats, progress,
                                                             false, 0, global);
  if (activity) activity->setRatedBook(fullPath, {});
  return activity;
}

std::unique_ptr<Activity> createRatingActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                               const std::string& fullPath, const std::string& title,
                                               const std::string& author) {
  return makeUniqueNoThrow<BookRatingActivity>(renderer, mappedInput, fullPath, title, author);
}

bool resetBookReaderSettings(const std::string& fullPath) {
  if (!FsHelpers::hasEpubExtension(fullPath)) {
    return false;
  }
  return EpubReaderActivity::resetBookReaderSettings(fullPath);
}

std::vector<std::string> epubRenderModeOptions() {
  return {I18N.get(StrId::STR_RENDER_MODE_CROSSINK_DEFAULT), I18N.get(StrId::STR_RENDER_MODE_BALANCED),
          I18N.get(StrId::STR_RENDER_MODE_LIGHT)};
}

uint8_t epubRenderModeDisplayIndex(const uint8_t renderMode) {
  switch (static_cast<EpubRenderMode>(renderMode)) {
    case EpubRenderMode::Balanced:
      return 1;
    case EpubRenderMode::Light:
      return 2;
    case EpubRenderMode::CrossInkDefault:
    default:
      return 0;
  }
}

uint8_t epubRenderModeForDisplayIndex(const uint8_t displayIndex) {
  switch (displayIndex) {
    case 1:
      return static_cast<uint8_t>(EpubRenderMode::Balanced);
    case 2:
      return static_cast<uint8_t>(EpubRenderMode::Light);
    case 0:
    default:
      return static_cast<uint8_t>(EpubRenderMode::CrossInkDefault);
  }
}

std::string confirmationHeading(const StrId actionLabelId) {
  return std::string(tr(STR_CONFIRM)) + ": " + std::string(I18N.get(actionLabelId));
}

bool isBookCompleted(const std::string& fullPath) {
  const std::string cachePath = bookStatsCachePath(fullPath);
  return !cachePath.empty() && BookReadingStats::load(cachePath).isCompleted;
}

bool isBookStatsTrackingEnabled(const std::string& fullPath) {
  return BookStatsTracking::isBookEnabled(bookStatsCachePath(fullPath));
}

bool toggleBookStatsTracking(const std::string& fullPath, bool& enabled) {
  if (!hasReadingStats(fullPath) || !SETTINGS.shouldTrackReadingStats()) return false;
  const std::string cachePath = bookStatsCachePath(fullPath);
  enabled = !BookStatsTracking::isBookEnabled(cachePath);
  if (BookStatsTracking::setBookEnabled(cachePath, enabled)) return true;
  enabled = BookStatsTracking::isBookEnabled(cachePath);
  return false;
}

bool toggleBookCompleted(const std::string& fullPath, const std::string& displayName, bool& completed) {
  const bool isEpub = FsHelpers::hasEpubExtension(fullPath);
  const bool isXtc = FsHelpers::hasXtcExtension(fullPath);
  if (!isEpub && !isXtc) {
    return false;
  }

  Epub epub(fullPath, "/.crosspoint");
  Xtc xtc(fullPath, "/.crosspoint");
  std::string cachePath;
  std::string title;
  std::string author;
  if (isEpub) {
    epub.setupCacheDir();
    cachePath = epub.getCachePath();
    title = epub.getTitle();
    author = epub.getAuthor();
  } else {
    if (!xtc.load()) {
      return false;
    }
    xtc.setupCacheDir();
    cachePath = xtc.getCachePath();
    title = xtc.getTitle();
    author = xtc.getAuthor();
  }

  BookReadingStats stats = BookReadingStats::load(cachePath);
  completed = !stats.isCompleted;
  stats.isCompleted = completed;
  const bool trackStats = BookStatsTracking::isEnabled(cachePath);
  if (completed && trackStats && !stats.finishedDateManual) {
    ReadingStatsDateTime now;
    if (getCurrentLocalReadingStatsDateTime(now)) {
      stats.finishedDate = now.date;
    }
  }

  if (!stats.save(cachePath)) {
    LOG_ERR("BookActions", "Could not save completion for: %s", fullPath.c_str());
    return false;
  }
  if (trackStats) {
    GlobalReadingStats globalStats = GlobalReadingStats::load();
    if (completed) {
      globalStats.completedBooks++;
    } else if (globalStats.completedBooks > 0) {
      globalStats.completedBooks--;
    }
    globalStats.save();
  }

  // Changing completion status does not open a book. The reader adds it to
  // recents if it is opened again after being marked unfinished.
  if (SETTINGS.removeReadBooksFromRecents && completed) RECENT_BOOKS.removeByPath(fullPath);

  if (isEpub && completed && SETTINGS.moveFinishedToReadFolder && fullPath.rfind("/Read/", 0) != 0) {
    const std::string oldCachePath = epub.getCachePath();
    const std::string dstPath = BookMoveUtils::buildReadFolderDestination(fullPath);
    LOG_INF("BookActions", "Moving completed epub: %s -> %s", fullPath.c_str(), dstPath.c_str());
    if (!Storage.rename(fullPath.c_str(), dstPath.c_str())) {
      LOG_ERR("BookActions", "Failed to move book to 'Read' folder");
      snprintf(APP_STATE.pendingAlertTitle, sizeof(APP_STATE.pendingAlertTitle), "%s",
               tr(STR_MOVE_TO_READ_FAILED_TITLE));
      snprintf(APP_STATE.pendingAlertBody, sizeof(APP_STATE.pendingAlertBody), tr(STR_MOVE_TO_READ_FAILED_BODY),
               displayName.c_str());
      APP_STATE.pendingAlertGoHomeOnBack.store(false, std::memory_order_relaxed);
      APP_STATE.hasPendingAlert.store(true, std::memory_order_release);
      return true;
    }

    BookMoveUtils::migrateMovedEpubState(fullPath, dstPath, oldCachePath, title, author,
                                         !SETTINGS.removeReadBooksFromRecents);
  }

  return true;
}

void drawToast(const GfxRenderer& renderer, const char* msg) {
  constexpr int toastPadX = 20;
  constexpr int toastPadY = 12;
  const int msgW = renderer.getTextWidth(UI_10_FONT_ID, msg);
  const int msgH = renderer.getLineHeight(UI_10_FONT_ID);
  const int toastW = msgW + toastPadX * 2;
  const int toastH = msgH + toastPadY * 2;
  const int toastX = (renderer.getScreenWidth() - toastW) / 2;
  const int toastY = (renderer.getScreenHeight() - toastH) / 2;
  renderer.fillRect(toastX, toastY, toastW, toastH, true);
  renderer.drawText(UI_10_FONT_ID, toastX + toastPadX, toastY + toastPadY, msg, false);
  renderer.displayBuffer();
}

namespace {
// A question first; the action only on Confirm.
void ask(const MenuHost& host, const std::string& heading, const std::string& title, std::function<void()> yes) {
  host.open(makeUniqueNoThrow<ConfirmationActivity>(host.renderer, host.input, heading, title),
            [host, yes = std::move(yes)](const ActivityResult& answer) {
              if (!answer.isCancelled) yes();
              host.changed();
            });
}

void say(const MenuHost& host, const char* message) {
  drawToast(host.renderer, message);
  delay(1000);
}
}  // namespace

void confirmDelete(const MenuHost& host, const RecentBook& book) {
  ask(host, std::string(tr(STR_DELETE)) + "? ", book.title, [path = book.path] {
    clearFileMetadata(path);
    if (!Storage.remove(path.c_str())) {
      LOG_ERR("BKA", "Failed to delete file: %s", path.c_str());
      return;
    }
    library::invalidateLibraryIndex();
    RECENT_BOOKS.removeByPath(path);
  });
}

void showMenu(const MenuHost& host, const RecentBook& book, const bool includeRemoveFromRecents,
              const bool ignoreInitialConfirmRelease) {
  std::vector<FileBrowserActionActivity::MenuItem> items =
      buildBookActionItems(book.path, includeRemoveFromRecents);
  if (canSendNearby(book.path)) items.push_back({FileBrowserAction::SendNearby, StrId::STR_SEND_NEARBY_BOOK});

  host.open(
      makeUniqueNoThrow<FileBrowserActionActivity>(host.renderer, host.input, book.title, std::move(items),
                                                   ignoreInitialConfirmRelease),
      [host, book](const ActivityResult& result) {
        const auto* chosen = std::get_if<FileBrowserActionResult>(&result.data);
        if (result.isCancelled || !chosen) return;

        switch (static_cast<FileBrowserAction>(chosen->action)) {
          case FileBrowserAction::ToggleBookStatsTracking: {
            bool enabled = false;
            if (!toggleBookStatsTracking(book.path, enabled)) {
              const std::string error = std::string(tr(STR_TRACK_READING_STATS)) + " " + tr(STR_FAILED_LOWER);
              drawToast(host.renderer, error.c_str());
            }
            host.changed();
            return;
          }
          case FileBrowserAction::ReadingStats:
            host.open(createReadingStatsActivity(host.renderer, host.input, book.path, book.title),
                      [host](const ActivityResult&) { host.changed(); });
            return;
          case FileBrowserAction::Delete:
            confirmDelete(host, book);
            return;
          case FileBrowserAction::DeleteCache:
            ask(host, confirmationHeading(StrId::STR_DELETE_CACHE), book.title, [host, path = book.path] {
              if (!clearBookCache(path)) {
                LOG_ERR("BKA", "Failed to clear book cache for: %s", path.c_str());
              } else {
                say(host, tr(STR_BOOK_CACHE_DELETED));
              }
            });
            return;
          case FileBrowserAction::DeleteStats:
            ask(host, confirmationHeading(StrId::STR_DELETE_BOOK_STATS), book.title, [host, path = book.path] {
              if (!deleteBookStats(path)) {
                LOG_ERR("BKA", "Failed to delete book stats for: %s", path.c_str());
              } else {
                say(host, tr(STR_BOOK_STATS_DELETED));
              }
            });
            return;
          case FileBrowserAction::ResetReaderSettings:
            ask(host, confirmationHeading(StrId::STR_RESET_BOOK_READER_SETTINGS), book.title,
                [host, path = book.path] {
                  if (!resetBookReaderSettings(path)) {
                    LOG_ERR("BKA", "Failed to reset reader settings for: %s", path.c_str());
                  } else {
                    say(host, tr(STR_BOOK_READER_SETTINGS_RESET));
                  }
                });
            return;
          case FileBrowserAction::Rate:
            host.open(createRatingActivity(host.renderer, host.input, book.path, book.title, book.author),
                      [host](const ActivityResult&) { host.changed(); });
            return;
          case FileBrowserAction::ToggleCompleted: {
            bool completed = false;
            if (toggleBookCompleted(book.path, book.title, completed)) {
              say(host, completed ? tr(STR_MARKED_FINISHED) : tr(STR_MARKED_UNFINISHED));
            }
            host.changed();
            return;
          }
          case FileBrowserAction::EpubRenderMode: {
            const uint8_t current = epubRenderModeDisplayIndex(EpubReaderActivity::loadBookRenderMode(book.path));
            host.open(makeUniqueNoThrow<OptionSelectionActivity>(host.renderer, host.input, "BookEpubRenderMode",
                                                                 StrId::STR_EPUB_RENDER_MODE, epubRenderModeOptions(),
                                                                 current),
                      [host, path = book.path](const ActivityResult& picked) {
                        const auto* selection = std::get_if<OptionSelectionResult>(&picked.data);
                        if (!picked.isCancelled && selection &&
                            !EpubReaderActivity::saveBookRenderMode(path,
                                                                    epubRenderModeForDisplayIndex(selection->index))) {
                          LOG_ERR("BKA", "Failed to save render mode for: %s", path.c_str());
                        }
                        host.changed();
                      });
            return;
          }
          case FileBrowserAction::RemoveFromRecents:
            ask(host, tr(STR_REMOVE_FROM_RECENTS), book.title,
                [path = book.path] { RECENT_BOOKS.removeByPath(path); });
            return;
          case FileBrowserAction::SendNearby:
            activityManager.goToNearbyBookSend(book.path, false);
            return;
          default:  // file and picture actions never appear in a book's menu
            return;
        }
      });
}

}  // namespace BookActions
