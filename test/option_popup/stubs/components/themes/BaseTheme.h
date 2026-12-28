#pragma once

#include <cstdint>

class GfxRenderer;

struct Rect {
  int x;
  int y;
  int width;
  int height;
  explicit Rect(int x = 0, int y = 0, int width = 0, int height = 0) : x(x), y(y), width(width), height(height) {}
};

#include "components/OptionSheet.h"

struct ThemeMetrics {
  int buttonHintsHeight = 0;
  int scrollBarWidth = 0;
  int scrollBarRightOffset = 0;
  int optionPopupInnerPadding = 0;
  int optionPopupTitleGap = 0;
  bool optionPopupSelectionLight = false;
  int optionPopupDialogSideMargin = 0;
};
