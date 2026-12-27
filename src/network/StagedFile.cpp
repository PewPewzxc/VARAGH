#include "StagedFile.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <Logging.h>
#include <Memory.h>
#include <Txt.h>
#include <Xtc.h>

#include <algorithm>
#include <cstring>

#include "RecentBooksStore.h"
#include "util/BookCacheUtils.h"
#include "util/BookMoveUtils.h"

bool StagedFile::begin() {
  constexpr size_t BATCH_BYTES = 4096;
  discard();
  Storage.mkdir("/.crosspoint");
  size_ = 0;
  ok_ = Storage.openFileForWrite("XFER", tempPath_, file_);
  if (!ok_) return false;
  // Network chunks are small; without memory for the batch every chunk is simply its own card write.
  batch_ = makeUniqueNoThrow<uint8_t[]>(BATCH_BYTES);
  if (batch_) file_.beginWriteBatch(batch_.get(), BATCH_BYTES);
  return true;
}

bool StagedFile::write(const uint8_t* data, const size_t length) {
  if (!file_ || !ok_) return false;
  ok_ = file_.write(data, length) == length;
  if (ok_) size_ += length;
  return ok_;
}

bool StagedFile::finish() {
  if (!file_) return false;
  const bool closed = file_.close();
  batch_.reset();
  if (ok_ && closed) return true;
  LOG_ERR("XFER", "Incomplete write: %s", tempPath_);
  Storage.remove(tempPath_);
  return false;
}

bool StagedFile::publish(const char* destPath) {
  // replaceFile() would take an unrelated "<name>.bak" for its own, so use it only to replace.
  if (Storage.exists(destPath) ? Storage.replaceFile(tempPath_, destPath) : Storage.rename(tempPath_, destPath)) {
    return true;
  }
  LOG_ERR("XFER", "Could not rename %s to %s", tempPath_, destPath);
  Storage.remove(tempPath_);
  return false;
}

void StagedFile::discard() {
  file_.close();
  batch_.reset();
  if (Storage.exists(tempPath_)) Storage.remove(tempPath_);
}

namespace {
const char* bookType(const std::string& path) {
  if (FsHelpers::hasEpubExtension(path)) return "epub";
  if (FsHelpers::hasXtcExtension(path)) return "xtc";
  if (FsHelpers::hasTxtExtension(path) || FsHelpers::hasMarkdownExtension(path)) return "txt";
  return "";
}

std::string bookCachePath(const std::string& path, const char* type) {
  if (strcmp(type, "epub") == 0) return Epub::cachePathForFilePath(path, "/.crosspoint");
  if (strcmp(type, "xtc") == 0) return Xtc(path, "/.crosspoint").getCachePath();
  return Txt(path, "/.crosspoint").getCachePath();
}
}  // namespace

bool renameKeepingBookState(const std::string& oldPath, const std::string& newPath) {
  const char* type = bookType(oldPath);
  const bool sameType = strcmp(type, bookType(newPath)) == 0;
  const std::string oldCache = *type ? bookCachePath(oldPath, type) : "";
  if (oldCache.empty() || !sameType || !Storage.exists(oldCache.c_str())) {
    // Not a book, or one never opened: only the file itself moves.
    if (!Storage.rename(oldPath.c_str(), newPath.c_str())) return false;
    clearBookCachePreservingUserState(oldPath);
    clearBookCachePreservingUserState(newPath);
    return true;
  }
  // A deleted book of the new name leaves its state behind, which would block the move.
  const std::string newCache = bookCachePath(newPath, type);
  if (Storage.exists(newCache.c_str())) Storage.removeDir(newCache.c_str());

  std::string title = oldPath.substr(oldPath.rfind('/') + 1);
  title.erase(title.rfind('.'));
  std::string author;
  const auto& recents = RECENT_BOOKS.getBooks();
  const auto recent =
      std::find_if(recents.begin(), recents.end(), [&](const RecentBook& book) { return book.path == oldPath; });
  if (recent != recents.end()) {
    if (!recent->title.empty()) title = recent->title;
    author = recent->author;
  }
  return BookMoveUtils::migrateRenamedBookState(oldPath, newPath, oldCache, title, author, type) !=
         BookMoveUtils::RenameMigrationResult::RolledBack;
}
