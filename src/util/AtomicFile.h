#pragma once

#include <HalStorage.h>
#include <Logging.h>

#include <string>

// Small state files (reading position, bookmarks, statistics): an interrupted save leaves the old file or the
// new one, never half of one. Write to atomicTempPath(path), then call finishAtomicWrite().

inline std::string atomicTempPath(const std::string& path) { return path + ".tmp"; }

// `written`: every write to `file` succeeded.
inline bool finishAtomicWrite(const char* moduleName, HalFile& file, bool written, const std::string& path) {
  written = file.sync() && written;
  written = file.close() && written;
  const std::string tempPath = atomicTempPath(path);
  if (written && Storage.replaceFile(tempPath.c_str(), path.c_str())) return true;
  // With neither file in its place the finished temporary one is all there is.
  if (!written || Storage.exists(path.c_str())) Storage.remove(tempPath.c_str());
  LOG_ERR(moduleName, "Could not save %s", path.c_str());
  return false;
}

inline bool writeFileAtomic(const char* moduleName, const std::string& path, const uint8_t* data, const size_t size) {
  HalFile file;
  if (!Storage.openFileForWrite(moduleName, atomicTempPath(path), file)) return false;
  return finishAtomicWrite(moduleName, file, file.write(data, size) == size, path);
}

// Before reading: a power cut in the middle of the exchange leaves the complete old file as path.bak.
inline void recoverAtomicFile(const std::string& path) {
  const std::string backup = path + ".bak";
  if (!Storage.exists(path.c_str()) && Storage.exists(backup.c_str())) Storage.rename(backup.c_str(), path.c_str());
}
