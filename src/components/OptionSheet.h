#pragma once

// Include after Rect is declared (BaseTheme.h does).
#include <cstdint>
#include <string>
#include <vector>

namespace freeink {
struct Icon;
}

// The one pop-up (menus, value lists, confirmations): a sheet at the bottom of the screen.
struct OptionSheet {
  Rect sheet;
  std::vector<std::string> titleLines;
  std::vector<std::string> noteLines;
  std::vector<Rect> rows;  // the rows on screen; rows[0] shows options[first]
  Rect cancel;             // footer of a list with Save
  Rect save;
  int first = 0;
  int textX = 0;  // where row labels start
  bool bigButtons = false;  // touch confirmation: two large buttons
};

struct OptionSheetState {
  int focused = -1;  // row the buttons are on
  int current = -1;  // value in use, marked with a tick
  int primary = -1;
  int dividerAfter = -1;
  bool saveFocused = false;
  const std::vector<bool>* disabled = nullptr;
  const std::vector<const freeink::Icon*>* icons = nullptr;
  const std::vector<int8_t>* switches = nullptr;  // per row: -1 none, 0 off, 1 on
  const char* cancelLabel = nullptr;
  const char* saveLabel = nullptr;
};
