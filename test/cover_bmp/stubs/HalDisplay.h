#pragma once

struct HalDisplay {
  int getDisplayWidth() const { return 800; }
  int getDisplayHeight() const { return 480; }
};
inline HalDisplay display;
