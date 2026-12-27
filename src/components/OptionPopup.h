#pragma once
#include <HalGPIO.h>
#include <I18n.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "GfxRenderer.h"
#include "MappedInputManager.h"
#include "activities/RenderLock.h"
#include "components/TouchActionButtons.h"
#include "components/UIScale.h"
#include "components/UIThemeTokens.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/ButtonNavigator.h"

class OptionPopup {
 public:
  struct Note {
    constexpr Note(const char* label = nullptr, const char* body = nullptr) : boldLabel(label), body(body) {}

    const char* boldLabel;
    const char* body;

    bool visible() const { return body != nullptr; }
  };

  void show(StrId titleId, const StrId* optionIds, int optionCount, int currentIndex, std::function<void(int)> onSelect,
            Note note = Note()) {
    std::vector<std::string> options;
    for (int i = 0; i < optionCount; i++) options.emplace_back(I18N.get(optionIds[i]));
    show(I18N.get(titleId), options, currentIndex, std::move(onSelect), note);
  }

  void show(const char* titleStr, const char* const* options, int optionCount, int currentIndex,
            std::function<void(int)> onSelect, Note note = Note()) {
    show(titleStr, std::vector<std::string>(options, options + optionCount), currentIndex, std::move(onSelect), note);
  }

  void show(StrId titleId, const std::vector<std::string>& options, int currentIndex, std::function<void(int)> onSelect,
            Note note = Note()) {
    show(I18N.get(titleId), options, currentIndex, std::move(onSelect), note);
  }

  void setCancelCallback(std::function<void()> onCancel) { onCancelCallback = std::move(onCancel); }

  // Disabled rows stay visible for context but cannot receive touch or button
  // selection. The caller supplies one flag per option after show().
  void setDisabledOptions(std::vector<bool> disabled) {
    disabledOptions = std::move(disabled);
    if (disabledOptions.size() != ownedStrings.size()) disabledOptions.assign(ownedStrings.size(), false);
    selectedIndex = firstEnabledIndex(selectedIndex, 1);
    firstOptionIndex = -1;
    invalidateLayout();
  }

  // Confirmation-style option lists can mark one option as the primary action
  // without changing the appearance of ordinary option selectors.
  void setPrimaryOptionIndex(const int index) {
    primaryOptionIndex = index;
    invalidateLayout();
  }

  // The sheet never rises above this line.
  void setTopLimit(const int y) {
    topLimit = y;
    invalidateLayout();
  }

  void setDividerAfterOption(const int index) { dividerAfterOption = index; }

  void show(const char* titleStr, const std::vector<std::string>& options, int currentIndex,
            std::function<void(int)> onSelect, Note note = Note()) {
    waitForFrame();
    title = titleStr;
    ownedStrings = options;
    onSelectCallback = std::move(onSelect);
    popupNote = note;
    onCancelCallback = nullptr;
    primaryOptionIndex = -1;
    dividerAfterOption = -1;
    topLimit = DEFAULT_TOP_LIMIT;
    actionMenu = false;
    icons.clear();
    switches.clear();
    activate(currentIndex);
  }

  // Dismiss on the press edge and suppress its matching release, so an
  // activity revealed beneath a popup cannot receive the same tap.
  void setDismissOnOutsideTouchDown(bool enabled) { dismissOnOutsideTouchDown = enabled; }

  bool handleInput(MappedInputManager& input, const std::function<void()>& requestUpdate) {
    if (!active) return false;

    const int count = static_cast<int>(ownedStrings.size());
    if (count <= 0) {
      active = false;
      return true;
    }
    int tx = 0;
    int ty = 0;
    if (input.wasScreenTouchDown(tx, ty)) {
      touchDownOptionIndex = -1;
      if (!layoutShown()) return true;
      const auto& hitLayout = layout;
      for (int i = 0; i < static_cast<int>(hitLayout.rows.size()); i++) {
        if (contains(hitLayout.rows[i], tx, ty)) {
          const int optionIndex = hitLayout.first + i;
          if (isDisabled(optionIndex)) break;
          touchDownOptionIndex = optionIndex;
          break;
        }
      }
      if (dismissOnOutsideTouchDown && !contains(hitLayout.sheet, tx, ty)) {
        input.suppressCurrentTouchContact();
        cancel(requestUpdate);
        return true;
      }
      return true;
    }

    if (input.wasScreenTapped(tx, ty)) {
      if (!layoutShown()) return true;
      const auto& hitLayout = layout;
      if (touchDownOptionIndex >= 0) {
        selectedIndex = touchDownOptionIndex;
        touchDownOptionIndex = -1;
        select(input, requestUpdate, false);
        return true;
      }
      for (int i = 0; i < static_cast<int>(hitLayout.rows.size()); i++) {
        if (contains(hitLayout.rows[i], tx, ty)) {
          const int optionIndex = hitLayout.first + i;
          if (!isDisabled(optionIndex)) {
            selectedIndex = optionIndex;
            select(input, requestUpdate, false);
          }
          return true;
        }
      }
      // Taps on the dialog chrome (title, padding) keep the popup open; taps outside dismiss it
      if (contains(hitLayout.sheet, tx, ty)) return true;
      cancel(requestUpdate);
      return true;
    }

    const auto swipe = input.wasSwipe();
    if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down) {
      const int visibleCount = shownRows;
      if (visibleCount > 0 && visibleCount < count) {
        const int delta = swipe == MappedInputManager::SwipeDir::Up ? visibleCount : -visibleCount;
        const int top = firstOptionIndex < 0 ? shownFirst.load() : firstOptionIndex.load();
        const int next = std::clamp(top + delta, 0, count - visibleCount);
        if (next != top) {
          firstOptionIndex = next;
          invalidateLayout();
          requestUpdate();
        }
      }
      touchDownOptionIndex = -1;
      return true;
    }

    const int visibleCount = std::max(1, shownRows.load());
    const auto movePrevious = [&](const bool page) {
      const int next = page ? ButtonNavigator::previousPageIndex(selectedIndex, count, visibleCount)
                            : ButtonNavigator::previousIndex(selectedIndex, count);
      selectedIndex = firstEnabledIndex(next, -1);
      followSelection(count);
      invalidateLayout();
      requestUpdate();
    };
    const auto moveNext = [&](const bool page) {
      const int next = page ? ButtonNavigator::nextPageIndex(selectedIndex, count, visibleCount)
                            : ButtonNavigator::nextIndex(selectedIndex, count);
      selectedIndex = firstEnabledIndex(next, 1);
      followSelection(count);
      invalidateLayout();
      requestUpdate();
    };
    buttonNavigator.onPreviousRelease([&movePrevious] { movePrevious(false); });
    buttonNavigator.onNextRelease([&moveNext] { moveNext(false); });
    buttonNavigator.onPreviousContinuous([&movePrevious] { movePrevious(true); });
    buttonNavigator.onNextContinuous([&moveNext] { moveNext(true); });

    if (input.wasPressed(MappedInputManager::Button::Confirm)) {
      select(input, requestUpdate, true);
      return true;
    } else if (input.wasReleased(MappedInputManager::Button::Back)) {
      // Consume the release that closes the popup so a reader does not also
      // treat it as its Back-to-Home action on the following frame.
      cancel(requestUpdate);
      return true;
    }
    return true;
  }

  bool processRender(GfxRenderer& renderer, const MappedInputManager& input) const {
    drawing = true;
    if (!active) {
      drawing = false;
      return false;
    }
    const auto popupLabels = input.mapLabels(
        input.withBackArrow(tr(STR_BACK)), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
    GUI.drawButtonHints(renderer, popupLabels.btn1, popupLabels.btn2, popupLabels.btn3, popupLabels.btn4, true);
    render(renderer);
    renderer.displayBuffer();
    return true;
  }

  // Render task, or a caller that holds the render lock.
  void render(const GfxRenderer& renderer) const {
    drawing = true;
    if (active) drawSheet(renderer);
    drawing = false;
  }

 private:
  void drawSheet(const GfxRenderer& renderer) const {
    const auto& sheet = getLayout(renderer);
    OptionSheetState state;
    // The grey row is only for buttons; a finger needs no cursor.
    state.focused = freeink::ui::focusRowsVisible() ? selectedIndex : -1;
    state.current = actionMenu || primaryOptionIndex >= 0 ? -1 : currentOption;
    state.primary = primaryOptionIndex;
    state.dividerAfter = dividerAfterOption;
    state.disabled = &disabledOptions;
    state.icons = &icons;
    state.switches = &switches;
    GUI.drawOptionPopup(renderer, sheet, ownedStrings, state);
  }

 public:

  // Rows that turn something on or off show a switch: -1 none, 0 off, 1 on.
  void setSwitches(std::vector<int8_t> rowSwitches) { switches = std::move(rowSwitches); }

  // A list of things to do rather than values to choose: no tick, and one icon per row.
  void setActions(std::vector<const freeink::Icon*> rowIcons = {}) {
    actionMenu = true;
    icons = std::move(rowIcons);
    invalidateLayout();
  }

  bool isActive() const { return active; }

  void dismiss(MappedInputManager& input, const std::function<void()>& requestUpdate) {
    if (active) cancel(requestUpdate);
  }

 private:
  // Only render() computes the layout; handleInput() reads it once it is on screen. loop() runs while the
  // render task draws, so recomputing it there freed the lines being drawn.
  const OptionSheet& getLayout(const GfxRenderer& renderer) const {
    if (!layoutStale) return layout;
    layoutReady = false;
    layoutStale = false;

    const auto& metrics = UITheme::getInstance().getMetrics();
    const int pageWidth = renderer.getScreenWidth();
    const int bottom = renderer.getScreenHeight() - metrics.buttonHintsHeight;
    const int optionFontId = uiScaleSpec().bodyFontId;
    const bool touch = gpio.hasTouch();
    const int optionCount = static_cast<int>(ownedStrings.size());
    constexpr int side = 24;

    layout = OptionSheet();
    layout.bigButtons = touch && primaryOptionIndex >= 0 && optionCount == 2;

    const int rowHeight = layout.bigButtons ? TouchActionButtons::kDefaultHeight
                                            : std::max<int>(renderer.getLineHeight(optionFontId) + 16,
                                                            touch ? uiTouchRowHeight() : 44);
    const int gap = layout.bigButtons ? TouchActionButtons::kDefaultGap : 0;
    const int edge = layout.bigButtons ? 16 : 0;  // air above and below the buttons

    const int textWidth = std::max(1, pageWidth - side * 2);
    layout.titleLines =
        renderer.wrappedText(UI_12_FONT_ID, title.c_str(), textWidth, 4, EpdFontFamily::BOLD);
    if (popupNote.visible()) {
      const std::string note =
          popupNote.boldLabel ? std::string(popupNote.boldLabel) + " " + popupNote.body : popupNote.body;
      // Two rows must stay visible below the text, also in landscape.
      const int room = bottom - topLimit - 42 - edge * 2 - rowHeight * 2 - gap -
                       static_cast<int>(layout.titleLines.size()) * renderer.getLineHeight(UI_12_FONT_ID);
      layout.noteLines = renderer.wrappedText(UI_10_FONT_ID, note.c_str(), textWidth,
                                              std::clamp(room / renderer.getLineHeight(UI_10_FONT_ID), 1, 8));
    }
    const int headHeight = 20 + static_cast<int>(layout.titleLines.size()) * renderer.getLineHeight(UI_12_FONT_ID) +
                           static_cast<int>(layout.noteLines.size()) * renderer.getLineHeight(UI_10_FONT_ID) +
                           (layout.noteLines.empty() ? 18 : 22);

    const bool hasIcons = std::any_of(icons.begin(), icons.end(), [](const freeink::Icon* i) { return i != nullptr; });
    layout.textX = hasIcons ? side + 52 : side;

    const int listRoom = std::max(rowHeight, bottom - topLimit - headHeight - edge * 2);
    // A list of values never grows over the whole screen; the bar at its side says there is more.
    constexpr int maxValueRows = 7;
    const int fitting = (listRoom + gap) / (rowHeight + gap);
    const int room = actionMenu ? fitting : std::min(fitting, maxValueRows);
    const int visible = std::max(1, std::min(optionCount, room));
    const int selected = std::clamp(selectedIndex, 0, std::max(0, optionCount - 1));
    const int centered = std::clamp(selected - visible / 2, 0, optionCount - visible);
    const int wanted = firstOptionIndex;
    const int first = wanted < 0 ? centered : std::clamp(wanted, 0, optionCount - visible);
    const int listHeight = rowHeight * visible + gap * (visible - 1) + edge * 2;
    const int sheetHeight = headHeight + listHeight;
    layout.sheet = Rect{0, bottom - sheetHeight, pageWidth, sheetHeight};
    layout.first = first;
    shownFirst = first;
    shownRows = visible;

    const int firstRowY = layout.sheet.y + headHeight + edge;
    const int rowX = layout.bigButtons ? side : 0;
    for (int i = 0; i < visible; i++) {
      layout.rows.push_back(Rect{rowX, firstRowY + i * (rowHeight + gap), pageWidth - rowX * 2, rowHeight});
    }
    // The main button goes on top; Cancel stays at the bottom, away from a double tap.
    if (layout.bigButtons && visible == 2 && primaryOptionIndex == 1) std::swap(layout.rows[0], layout.rows[1]);

    layoutReady = true;
    return layout;
  }

  bool layoutShown() const { return layoutReady && !layoutStale; }
  void invalidateLayout() { layoutStale = true; }

  // A frame in progress may still draw the previous pop-up's texts.
  void waitForFrame() {
    active = false;
    if (drawing) RenderLock frame;
  }

  static bool contains(const Rect& rect, const int x, const int y) {
    return x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height;
  }

  std::atomic<bool> active{false};
  mutable std::atomic<bool> drawing{false};
  bool dismissOnOutsideTouchDown = false;
  std::string title;
  std::vector<std::string> ownedStrings;
  std::vector<bool> disabledOptions;
  int selectedIndex = 0;
  std::atomic<int> firstOptionIndex{-1};  // -1: around the selection
  mutable std::atomic<int> shownFirst{0};
  mutable std::atomic<int> shownRows{0};  // 0: not drawn yet
  int touchDownOptionIndex = -1;
  std::function<void(int)> onSelectCallback;
  std::function<void()> onCancelCallback;
  Note popupNote;
  int primaryOptionIndex = -1;
  int dividerAfterOption = -1;
  static constexpr int DEFAULT_TOP_LIMIT = 60;  // a strip of the screen behind keeps it readable as a sheet
  int topLimit = DEFAULT_TOP_LIMIT;
  ButtonNavigator buttonNavigator;
  std::vector<const freeink::Icon*> icons;
  bool actionMenu = false;
  std::vector<int8_t> switches;
  int currentOption = -1;
  mutable OptionSheet layout;
  mutable std::atomic<bool> layoutReady{false};
  mutable std::atomic<bool> layoutStale{true};

  void activate(int currentIndex) {
    invalidateLayout();
    firstOptionIndex = -1;
    shownRows = 0;
    touchDownOptionIndex = -1;
    disabledOptions.assign(ownedStrings.size(), false);
    if (ownedStrings.empty()) {
      active = false;
      onSelectCallback = nullptr;
      selectedIndex = 0;
      return;
    }

    const int count = static_cast<int>(ownedStrings.size());
    if (currentIndex < 0) {
      selectedIndex = 0;
    } else if (currentIndex >= count) {
      selectedIndex = count - 1;
    } else {
      selectedIndex = currentIndex;
    }
    currentOption = currentIndex;
    active = true;
  }

  void select(MappedInputManager& input, const std::function<void()>& requestUpdate, const bool suppressRelease) {
    if (isDisabled(selectedIndex)) return;
    active = false;
    suppressSelectionRelease(input, suppressRelease);
    // Taken out first: the callback may show() the next pop-up, which replaces the stored one.
    if (const auto onSelect = std::exchange(onSelectCallback, nullptr)) onSelect(selectedIndex);
    requestUpdate();
  }

  static void suppressSelectionRelease(MappedInputManager& input, const bool suppressRelease) {
    if (!suppressRelease) return;

    input.suppressNextConfirmRelease();
    // Some boards expose Power as Confirm directly. Consume its matching Power
    // release too, otherwise it can immediately re-run the shortcut that opened
    // this popup after the selection callback closes it.
    if (input.isPressed(MappedInputManager::Button::Power)) {
      input.suppressNextPowerRelease();
    }
  }

  void cancel(const std::function<void()>& requestUpdate) {
    active = false;
    if (const auto onCancel = std::exchange(onCancelCallback, nullptr)) onCancel();
    requestUpdate();
  }

  bool isDisabled(const int index) const {
    return index >= 0 && index < static_cast<int>(disabledOptions.size()) && disabledOptions[index];
  }

  int firstEnabledIndex(const int start, const int direction) const {
    if (ownedStrings.empty()) return 0;
    const int count = static_cast<int>(ownedStrings.size());
    int index = std::clamp(start, 0, count - 1);
    for (int attempts = 0; attempts < count; ++attempts) {
      if (!isDisabled(index)) return index;
      index = (index + (direction < 0 ? count - 1 : 1)) % count;
    }
    return std::clamp(start, 0, count - 1);
  }

  void followSelection(const int count) {
    const int visibleCount = shownRows;
    if (visibleCount == 0) return;
    const int maxTop = std::max(0, count - visibleCount);
    int top = std::clamp(firstOptionIndex < 0 ? shownFirst.load() : firstOptionIndex.load(), 0, maxTop);
    if (selectedIndex < top) {
      top = selectedIndex;
    } else if (selectedIndex >= top + visibleCount) {
      top = selectedIndex - visibleCount + 1;
    }
    firstOptionIndex = std::clamp(top, 0, maxTop);
  }
};
