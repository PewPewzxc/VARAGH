#pragma once

#include <algorithm>
#include <cstdint>

// Placement of an enlarged picture, one axis at a time. An origin is where the picture's left or top edge lies on
// the screen, so it is usually negative.
namespace ImageZoomGeometry {

// A picture smaller than the screen is centred; a larger one never leaves a gap at its edge.
constexpr int clampOrigin(const int origin, const int size, const int screen) {
  return size <= screen ? (screen - size) / 2 : std::clamp(origin, screen - size, 0);
}

// Keeps the point under `at` where it is while the picture changes its size.
constexpr int zoomOrigin(const int origin, const int oldSize, const int newSize, const int screen, const int at) {
  if (oldSize <= 0) return clampOrigin((screen - newSize) / 2, newSize, screen);
  const int64_t point = std::clamp(at - origin, 0, oldSize);
  return clampOrigin(at - static_cast<int>(point * newSize / oldSize), newSize, screen);
}

struct Size {
  int width = 0;
  int height = 0;
};

// Largest size with the picture's proportions that fits on the screen.
constexpr Size fit(const Size picture, const Size screen) {
  if (picture.width <= 0 || picture.height <= 0) return {};
  if (static_cast<int64_t>(picture.width) * screen.height >= static_cast<int64_t>(picture.height) * screen.width) {
    return {screen.width, std::max(1, picture.height * screen.width / picture.width)};
  }
  return {std::max(1, picture.width * screen.height / picture.height), screen.height};
}

}  // namespace ImageZoomGeometry
