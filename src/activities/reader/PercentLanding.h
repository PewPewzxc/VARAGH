#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>

// VARAGH: where a Go to % value lands, shown under the percent in both the
// reader drawer's Go to % pane and the full-screen selector (CrossPoint #3739).
struct PercentLanding {
  std::string chapter;     // chapter title; empty when the book has none
  uint32_t page = 0;       // 1-based page within the chapter; 0 = unknown
  uint32_t pageCount = 0;  // pages in that chapter; 0 = unknown
  bool estimated = false;  // true when the chapter is not laid out yet
};

// Called while the render lock is held (from render()); must not take it again.
using PercentLandingProvider = std::function<bool(float percent, PercentLanding& out)>;

// For books with fixed pages (TXT, XTC), where progress is page number / page count: 100% is the last page.
inline uint32_t pageForPercent(const float percent, const uint32_t pageCount) {
  const float page = std::clamp(percent, 0.0f, 100.0f) * static_cast<float>(pageCount) / 100.0f + 0.5f;
  return std::clamp<uint32_t>(static_cast<uint32_t>(page), 1, std::max<uint32_t>(pageCount, 1)) - 1;
}
