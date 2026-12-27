#include "BookCacheUtils.h"

#include <Epub.h>
#include <FsHelpers.h>
#include <Logging.h>
#include <Txt.h>
#include <Xtc.h>

#include <algorithm>
#include <initializer_list>
#include <string_view>

namespace {

std::string getBookCachePath(const std::string& path) {
  if (FsHelpers::hasEpubExtension(path)) {
    return Epub(path, "/.crosspoint").getCachePath();
  }
  if (FsHelpers::hasXtcExtension(path)) {
    return Xtc(path, "/.crosspoint").getCachePath();
  }
  if (FsHelpers::hasTxtExtension(path) || FsHelpers::hasMarkdownExtension(path)) {
    return Txt(path, "/.crosspoint").getCachePath();
  }
  return "";
}

// Reading statistics (stats.bin, stats_v5.bin ...) are always kept, as is the backup of a file whose save was cut off.
bool isKept(std::string_view name, const std::initializer_list<std::string_view> keep) {
  if (name.ends_with(".bak")) name.remove_suffix(4);
  if (name.starts_with("stats") && name.ends_with(".bin")) return true;
  return std::find(keep.begin(), keep.end(), name) != keep.end();
}

// Deletes everything else and never moves the kept files, so a power cut cannot lose them.
bool clearCacheDirectory(const std::string& cachePath, const std::initializer_list<std::string_view> keep) {
  if (cachePath.empty()) return false;
  if (!Storage.exists(cachePath.c_str())) return true;
  FsFile dir = Storage.open(cachePath.c_str());
  if (!dir || !dir.isDirectory()) {
    LOG_ERR("BookCache", "Cannot open cache directory: %s", cachePath.c_str());
    return false;
  }

  bool ok = true;
  bool empty = true;
  char name[256];
  for (FsFile entry = dir.openNextFile(); entry; entry = dir.openNextFile()) {
    const bool isDirectory = entry.isDirectory();
    entry.getName(name, sizeof(name));
    entry.close();
    if (!isDirectory && isKept(name, keep)) {
      empty = false;
      continue;
    }
    const std::string path = cachePath + "/" + name;
    if (!(isDirectory ? Storage.removeDir(path.c_str()) : Storage.remove(path.c_str()))) {
      LOG_ERR("BookCache", "Cannot delete %s", path.c_str());
      ok = false;
    }
  }
  if (FsHelpers::directoryIterationFailed(dir)) ok = false;
  dir.close();
  if (ok && empty) return Storage.removeDir(cachePath.c_str());
  return ok;
}

}  // namespace

bool isBookCacheDirectoryName(const char* name) {
  const std::string_view text = name ? name : "";
  return text.starts_with("epub_") || text.starts_with("txt_") || text.starts_with("xtc_");
}

void clearBookCache(const std::string& path) { clearBookCachePreservingUserState(path); }

bool clearBookCachePreservingUserState(const std::string& path) {
  return clearCacheDirectory(getBookCachePath(path), {"progress.bin", "reader_settings.bin", "dictionary.bin",
                                                      "dictionary_history.txt", "reading_stats_off"});
}

bool clearBookCacheDirectoryPreservingStats(const std::string& cachePath) {
  return clearCacheDirectory(cachePath, {"dictionary_history.txt", "reading_stats_off"});
}
