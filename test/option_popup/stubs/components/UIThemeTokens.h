#pragma once

#include <cstdint>

inline int16_t uiTouchRowHeight() { return 72; }

namespace freeink::ui {
inline bool& focusRowsVisible() {
  static bool visible = true;
  return visible;
}
}  // namespace freeink::ui
