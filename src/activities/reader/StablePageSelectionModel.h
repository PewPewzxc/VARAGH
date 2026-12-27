#pragma once

#include <algorithm>
#include <cstdint>

constexpr uint32_t clampStablePage(const uint32_t page, const uint32_t pageCount) {
  if (pageCount == 0) return 0;
  return std::clamp<uint32_t>(page, 1, pageCount);
}

constexpr uint32_t adjustStablePage(const uint32_t page, const int delta, const uint32_t pageCount) {
  if (pageCount == 0) return 0;
  const int64_t adjusted = static_cast<int64_t>(clampStablePage(page, pageCount)) + delta;
  return static_cast<uint32_t>(std::clamp<int64_t>(adjusted, 1, pageCount));
}

constexpr int16_t stablePageToPermille(const uint32_t page, const uint32_t pageCount) {
  if (pageCount <= 1) return 0;
  const uint64_t offset = clampStablePage(page, pageCount) - 1;
  return static_cast<int16_t>((offset * 1000) / (pageCount - 1));
}
