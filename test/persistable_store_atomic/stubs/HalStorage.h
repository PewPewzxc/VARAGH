#pragma once

#include <Arduino.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <unordered_map>

// In-memory card. Writes land in the file at once, like a card that loses power would keep them.
class HalFile {
 public:
  size_t size() const { return data->size(); }
  size_t position() const { return cursor; }
  bool seek(size_t target) { return (cursor = target) <= size(); }
  int read(void* output, size_t length) {
    if (cursor >= readLimit) return -1;
    const size_t count = std::min(length, data->size() - cursor);
    std::memcpy(output, data->data() + cursor, count);
    cursor += count;
    return static_cast<int>(count);
  }
  size_t write(const uint8_t* input, size_t length) {
    const size_t count = std::min(length, *room);
    data->append(reinterpret_cast<const char*>(input), count);
    *room -= count;
    return count;
  }
  size_t write(uint8_t byte) { return write(&byte, 1); }
  void beginWriteBatch(uint8_t*, size_t) {}
  bool endWriteBatch() { return true; }
  bool sync() { return true; }
  bool close() { return true; }

  std::string* data = nullptr;
  size_t* room = nullptr;
  size_t cursor = 0;
  size_t readLimit = SIZE_MAX;
};
using FsFile = HalFile;

class HalStorage {
 public:
  void reset() { *this = HalStorage(); }

  bool mkdir(const char*, bool = true) { return true; }
  bool exists(const char* path) const { return files.contains(path); }
  bool remove(const char* path) { return files.erase(path) > 0; }
  bool rename(const char* from, const char* to) {
    const auto source = files.find(from);
    if (source == files.end() || files.contains(to)) return false;
    files[to] = source->second;
    files.erase(from);
    return true;
  }
  bool replaceFile(const char* tempPath, const char* path) {
    if (failReplace) return false;
    files[path] = files.at(tempPath);
    return remove(tempPath);
  }
  bool openFileForWrite(const char*, const std::string& path, HalFile& file) {
    files[path].clear();
    file = HalFile{&files[path], &freeBytes};
    return true;
  }
  bool openFileForRead(const char*, const std::string& path, HalFile& file) {
    if (!files.contains(path)) return false;
    file = HalFile{&files[path], &freeBytes, 0, readLimit};
    return true;
  }

  std::unordered_map<std::string, std::string> files;
  size_t freeBytes = SIZE_MAX;
  size_t readLimit = SIZE_MAX;
  bool failReplace = false;
};

inline HalStorage Storage;
