#pragma once

#include <HalStorage.h>

#include <memory>
#include <string>

// A file coming in over the network. It is written under a fixed temporary name and gets its real
// name only when every byte is on the card, so a lost connection, a full card or a power cut never
// leaves half a book, and never costs the older file. The next transfer reuses a leftover.
class StagedFile {
 public:
  explicit StagedFile(const char* tempPath) : tempPath_(tempPath) {}

  bool begin();
  bool write(const uint8_t* data, size_t length);
  // True when all bytes reached the card. The file then waits under tempPath() for publish().
  bool finish();
  // Gives the finished file its real name, in place of an older file if there is one.
  bool publish(const char* destPath);
  void discard();

  size_t size() const { return size_; }
  const char* tempPath() const { return tempPath_; }

 private:
  const char* tempPath_;
  HalFile file_;
  std::unique_ptr<uint8_t[]> batch_;
  size_t size_ = 0;
  bool ok_ = false;
};

// Renames or moves a file. A book keeps its progress, bookmarks, clippings and statistics.
bool renameKeepingBookState(const std::string& oldPath, const std::string& newPath);
