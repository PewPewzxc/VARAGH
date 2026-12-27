#pragma once

#include <cstddef>
#include <string>

class HalFile {
 public:
  std::string content;  // what read() returns
  int read(void* out, const size_t length) {
    const size_t n = content.copy(static_cast<char*>(out), length);
    content.erase(0, n);
    return static_cast<int>(n);
  }
  explicit operator bool() const { return false; }
  bool isDirectory() const { return false; }
  bool allocationFailed() const { return false; }
  bool iterationFailed() const { return false; }
  HalFile openNextFile() { return {}; }
  void getName(char*, size_t) const {}
  void close() {}
};

class HalStorage {
 public:
  HalFile open(const char*) { return {}; }
};

inline HalStorage Storage;
inline void yield() {}
