#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Holds the last few error lines until the main loop writes them to the card
// (/.crosspoint/error.log, src/ErrorLog.cpp). hold() runs inside LOG_ERR from
// any task, mid-render or mid-SD-write, so it never waits, allocates or logs:
// when the hold is full or busy the line is only counted as dropped.
template <size_t Lines, size_t LineLen>
class ErrorHold {
 public:
  struct Entry {
    char text[LineLen];
    uint32_t freeHeap;
  };

  void hold(const char* line, const uint32_t freeHeap) {
    if (busy_.test_and_set(std::memory_order_acquire)) {
      dropped_.fetch_add(1, std::memory_order_relaxed);
      return;
    }
    if (count_ < Lines) {
      Entry& entry = entries_[count_++];
      strncpy(entry.text, line, LineLen - 1);
      entry.text[LineLen - 1] = '\0';
      const size_t len = strlen(entry.text);
      if (len != 0 && entry.text[len - 1] == '\n') entry.text[len - 1] = '\0';
      entry.freeHeap = freeHeap;
    } else {
      dropped_.fetch_add(1, std::memory_order_relaxed);
    }
    busy_.clear(std::memory_order_release);
  }

  // Moves the held lines into `out` (room for Lines) and returns how many.
  // Returns 0 without waiting if a hold() is running right now; the lines stay
  // for the next call. (Spinning could deadlock a single-core C3.)
  size_t take(Entry* out, size_t* dropped) {
    if (busy_.test_and_set(std::memory_order_acquire)) return 0;
    const size_t count = count_;
    memcpy(out, entries_, sizeof(Entry) * count);
    count_ = 0;
    busy_.clear(std::memory_order_release);
    if (dropped) *dropped = dropped_.exchange(0, std::memory_order_relaxed);
    return count;
  }

  bool pending() const { return count_ != 0 || dropped_.load(std::memory_order_relaxed) != 0; }

 private:
  Entry entries_[Lines] = {};
  size_t count_ = 0;
  std::atomic<size_t> dropped_{0};
  std::atomic_flag busy_ = ATOMIC_FLAG_INIT;
};
