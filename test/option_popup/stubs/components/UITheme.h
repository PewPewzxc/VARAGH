#pragma once

#include <vector>

#include "components/themes/BaseTheme.h"

class GfxRenderer;

class ThemeStub {
 public:
  void drawButtonHints(const GfxRenderer&, const char*, const char*, const char*, const char*, bool) const {}
  void drawOptionPopup(const GfxRenderer&, const OptionSheet& sheet, const std::vector<std::string>&,
                       const OptionSheetState& state) const {
    lastSheet = sheet;
    lastState = state;
  }

  const OptionSheet& getLastSheet() const { return lastSheet; }
  int getLastSelectedIndex() const { return lastState.focused; }
  int getLastFirstOptionIndex() const { return lastSheet.first; }
  int getLastCurrentIndex() const { return lastState.current; }
  int getLastDividerAfter() const { return lastState.dividerAfter; }

 private:
  mutable OptionSheet lastSheet;
  mutable OptionSheetState lastState;
};

class UITheme {
 public:
  static UITheme& getInstance() {
    static UITheme instance;
    return instance;
  }

  const ThemeMetrics& getMetrics() const { return metrics; }
  const ThemeStub& getTheme() const { return theme; }

 private:
  ThemeMetrics metrics{.buttonHintsHeight = 40,
                       .scrollBarWidth = 4,
                       .scrollBarRightOffset = 5,
                       .optionPopupInnerPadding = 12,
                       .optionPopupTitleGap = 8,
                       .optionPopupDialogSideMargin = 15};
  ThemeStub theme;
};

#define GUI UITheme::getInstance().getTheme()
