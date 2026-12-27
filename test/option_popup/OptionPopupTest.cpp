#include <gtest/gtest.h>

#include <functional>
#include <memory>

#include "components/OptionPopup.h"

namespace {

// The middle of the row shown at `index` on screen.
Rect rowAt(const OptionPopup& popup, const int index) {
  GfxRenderer renderer;
  popup.render(renderer);
  return GUI.getLastSheet().rows.at(static_cast<size_t>(index));
}

class PopupTouchHarness {
 public:
  explicit PopupTouchHarness(MappedInputManager& input) : input(input) {}

  void touchPopup(OptionPopup& popup, const int row, const std::function<void()>& requestUpdate) {
    const Rect box = rowAt(popup, row);
    input.injectTouchDown(400, box.y + box.height / 2);
    ASSERT_TRUE(popup.handleInput(input, requestUpdate));
    input.injectTouchRelease(400, box.y + box.height / 2);
    ASSERT_TRUE(popup.handleInput(input, requestUpdate));
  }

 private:
  MappedInputManager& input;
};

TEST(OptionPopup, ConsecutiveTouchSelectionsDoNotLoseSecondRelease) {
  GfxRenderer renderer;
  HalGPIO gpio;
  MappedInputManager input(gpio, renderer);
  OptionPopup popup;
  PopupTouchHarness touch(input);
  int firstSelections = 0;
  int secondSelections = 0;

  const char* firstOptions[] = {"First"};
  const char* secondOptions[] = {"Second"};
  popup.show("First popup", firstOptions, 1, 0, [&](const int selectedIndex) {
    EXPECT_EQ(selectedIndex, 0);
    ++firstSelections;
    // Quick Actions immediately reuses the popup for the next choice.
    popup.show("Second popup", secondOptions, 1, 0, [&](const int nextIndex) {
      EXPECT_EQ(nextIndex, 0);
      ++secondSelections;
    });
  });

  touch.touchPopup(popup, 0, [] {});
  EXPECT_EQ(firstSelections, 1);
  EXPECT_EQ(secondSelections, 0);
  ASSERT_TRUE(popup.isActive());

  touch.touchPopup(popup, 0, [] {});
  EXPECT_EQ(firstSelections, 1);
  EXPECT_EQ(secondSelections, 1);
  EXPECT_FALSE(popup.isActive());
}

TEST(OptionPopup, CallbackStaysAliveWhenItShowsTheNextPopup) {
  GfxRenderer renderer;
  HalGPIO gpio;
  MappedInputManager input(gpio, renderer);
  OptionPopup popup;
  const char* options[] = {"One"};
  const auto token = std::make_shared<int>(7);
  long owners = 0;
  popup.show("First", options, 1, 0, [&, token](const int) {
    popup.show("Second", options, 1, 0, [](const int) {});
    owners = token.use_count();
  });
  input.injectPowerConfirmPress();
  EXPECT_TRUE(popup.handleInput(input, [] {}));
  EXPECT_EQ(owners, 2);
}

TEST(OptionPopup, ButtonsKeepTheSelectionInViewBetweenFrames) {
  GfxRenderer renderer;
  HalGPIO gpio;
  MappedInputManager input(gpio, renderer);
  OptionPopup popup;
  std::vector<std::string> options;
  for (int i = 0; i < 25; ++i) options.push_back(std::to_string(i));
  popup.show("Long popup", options, 0, [](const int) {});
  popup.render(renderer);
  const int page = static_cast<int>(GUI.getLastSheet().rows.size());
  // Several presses while one frame is still being drawn.
  for (int i = 0; i < page + 1; ++i) {
    ButtonNavigator::injectNextRelease();
    EXPECT_TRUE(popup.handleInput(input, [] {}));
  }
  popup.render(renderer);
  EXPECT_EQ(GUI.getLastSelectedIndex(), page + 1);
  EXPECT_EQ(GUI.getLastFirstOptionIndex(), 2);
}

TEST(OptionPopup, MenuAndSortDecorationsDoNotLeakToNextPopup) {
  GfxRenderer renderer;
  OptionPopup popup;
  const char* options[] = {"First", "Second"};

  popup.show("Sort", options, 2, 1, [](const int) {});
  popup.setDividerAfterOption(0);
  popup.render(renderer);
  EXPECT_EQ(GUI.getLastCurrentIndex(), 1);
  EXPECT_EQ(GUI.getLastDividerAfter(), 0);

  popup.show("Menu", options, 2, 0, [](const int) {});
  popup.setActions();
  popup.render(renderer);
  EXPECT_EQ(GUI.getLastCurrentIndex(), -1);
  EXPECT_EQ(GUI.getLastDividerAfter(), -1);

  popup.show("Other", options, 2, 0, [](const int) {});
  popup.render(renderer);
  EXPECT_EQ(GUI.getLastCurrentIndex(), 0);
}

TEST(OptionPopup, SheetSitsOnTheButtonHints) {
  GfxRenderer renderer;
  OptionPopup popup;
  const char* options[] = {"One", "Two"};
  popup.show("Sheet", options, 2, 0, [](const int) {});
  popup.render(renderer);
  const Rect box = GUI.getLastSheet().sheet;
  EXPECT_EQ(box.y + box.height, renderer.getScreenHeight() - 40);
  EXPECT_EQ(box.width, renderer.getScreenWidth());
}

TEST(OptionPopup, PowerConfirmSelectionSuppressesItsPowerRelease) {
  GfxRenderer renderer;
  HalGPIO gpio;
  MappedInputManager input(gpio, renderer);
  OptionPopup popup;
  int selections = 0;

  const char* options[] = {"Toggle Frontlight"};
  popup.show("Quick Actions", options, 1, 0, [&](const int selectedIndex) {
    EXPECT_EQ(selectedIndex, 0);
    ++selections;
  });

  input.injectPowerConfirmPress();
  EXPECT_TRUE(popup.handleInput(input, [] {}));

  EXPECT_EQ(selections, 1);
  EXPECT_FALSE(popup.isActive());
  EXPECT_TRUE(input.isPowerReleaseSuppressed());

  input.injectPowerConfirmRelease();
  EXPECT_FALSE(input.wasReleased(MappedInputManager::Button::Power));
  // The global dispatcher and active reader can both observe the same
  // hardware release edge in one loop; neither may run the shortcut.
  EXPECT_FALSE(input.wasReleased(MappedInputManager::Button::Power));

  input.advanceInputFrame();
  input.injectPowerConfirmPress();
  input.injectPowerConfirmRelease();
  EXPECT_TRUE(input.wasReleased(MappedInputManager::Button::Power));
}

TEST(OptionPopup, DisabledTouchOptionDoesNotSelect) {
  GfxRenderer renderer;
  HalGPIO gpio;
  MappedInputManager input(gpio, renderer);
  OptionPopup popup;
  PopupTouchHarness touch(input);
  int selections = 0;

  const char* options[] = {"Unavailable"};
  popup.show("Sync & Transfer", options, 1, 0, [&](const int) { ++selections; });
  popup.setDisabledOptions({true});

  touch.touchPopup(popup, 0, [] {});
  EXPECT_EQ(selections, 0);
  EXPECT_TRUE(popup.isActive());
}

TEST(OptionPopup, OutsideTouchDismissesWhenEnabled) {
  GfxRenderer renderer;
  HalGPIO gpio;
  MappedInputManager input(gpio, renderer);
  OptionPopup popup;

  const char* options[] = {"Action"};
  popup.show("Image actions", options, 1, 0, [](const int) {});
  popup.setDismissOnOutsideTouchDown(true);

  // The finger that opened the sheet may still be down before it is drawn.
  input.injectTouchDown(0, 0);
  EXPECT_TRUE(popup.handleInput(input, [] {}));
  EXPECT_TRUE(popup.isActive());
  popup.render(renderer);

  input.injectTouchDown(0, 0);
  EXPECT_TRUE(popup.handleInput(input, [] {}));
  EXPECT_FALSE(popup.isActive());

  input.injectTouchRelease(0, 0);
  int touchX = 0;
  int touchY = 0;
  EXPECT_FALSE(input.wasScreenTapped(touchX, touchY));
}

TEST(OptionPopup, ButtonNavigationSkipsDisabledOptions) {
  GfxRenderer renderer;
  HalGPIO gpio;
  MappedInputManager input(gpio, renderer);
  OptionPopup popup;
  int selectedIndex = -1;

  const char* options[] = {"Sync Progress", "Nearby Position Sync", "Send to Nearby Device"};
  popup.show("Sync & Transfer", options, 3, 2, [&](const int index) { selectedIndex = index; });
  popup.setDisabledOptions({true, true, false});

  ButtonNavigator::injectNextRelease();
  EXPECT_TRUE(popup.handleInput(input, [] {}));
  input.injectPowerConfirmPress();
  EXPECT_TRUE(popup.handleInput(input, [] {}));
  EXPECT_EQ(selectedIndex, 2);
}

TEST(OptionPopup, SwipeMovesByAVisiblePage) {
  GfxRenderer renderer;
  HalGPIO gpio;
  MappedInputManager input(gpio, renderer);
  OptionPopup popup;
  PopupTouchHarness touch(input);
  int selectedIndex = -1;

  std::vector<std::string> options;
  for (int i = 0; i < 25; ++i) options.push_back(std::to_string(i));
  popup.show("Long popup", options, 0, [&](const int index) { selectedIndex = index; });

  popup.render(renderer);
  const int page = static_cast<int>(GUI.getLastSheet().rows.size());
  input.injectSwipe(MappedInputManager::SwipeDir::Up);
  EXPECT_TRUE(popup.handleInput(input, [] {}));
  popup.render(renderer);
  EXPECT_EQ(GUI.getLastFirstOptionIndex(), page);
  touch.touchPopup(popup, 0, [] {});
  EXPECT_EQ(selectedIndex, page);

  popup.show("Long popup", options, 24, [&](const int index) { selectedIndex = index; });
  popup.render(renderer);
  input.injectSwipe(MappedInputManager::SwipeDir::Down);
  EXPECT_TRUE(popup.handleInput(input, [] {}));
  popup.render(renderer);
  EXPECT_EQ(GUI.getLastFirstOptionIndex(), 25 - page * 2);
  touch.touchPopup(popup, 0, [] {});
  EXPECT_EQ(selectedIndex, 25 - page * 2);
}

TEST(OptionPopup, SwipeDoesNotHighlightTheTouchDownOption) {
  GfxRenderer renderer;
  HalGPIO gpio;
  MappedInputManager input(gpio, renderer);
  OptionPopup popup;

  std::vector<std::string> options;
  for (int i = 0; i < 25; ++i) options.push_back(std::to_string(i));
  popup.show("Long popup", options, 0, [](const int) {});

  // The second visible row is a tentative touch target. Do not redraw it as
  // selected until the contact completes as a tap rather than a swipe.
  const Rect second = rowAt(popup, 1);
  const int page = static_cast<int>(GUI.getLastSheet().rows.size());
  input.injectTouchDown(400, second.y + second.height / 2);
  EXPECT_TRUE(popup.handleInput(input, [] {}));
  popup.render(renderer);
  EXPECT_EQ(GUI.getLastSelectedIndex(), 0);

  input.injectSwipe(MappedInputManager::SwipeDir::Up);
  EXPECT_TRUE(popup.handleInput(input, [] {}));
  popup.render(renderer);
  EXPECT_EQ(GUI.getLastSelectedIndex(), 0);
  EXPECT_EQ(GUI.getLastFirstOptionIndex(), page);
}

TEST(OptionPopup, SwipeKeepsDisabledDestinationUnselectableWithoutWrapping) {
  GfxRenderer renderer;
  HalGPIO gpio;
  MappedInputManager input(gpio, renderer);
  OptionPopup popup;
  PopupTouchHarness touch(input);
  int selectedIndex = -1;

  std::vector<std::string> options;
  for (int i = 0; i < 25; ++i) options.push_back(std::to_string(i));
  popup.show("Long popup", options, 0, [&](const int index) { selectedIndex = index; });
  popup.render(renderer);
  const int page = static_cast<int>(GUI.getLastSheet().rows.size());
  std::vector<bool> disabled(25, false);
  disabled[static_cast<size_t>(page)] = true;
  popup.setDisabledOptions(std::move(disabled));

  input.injectSwipe(MappedInputManager::SwipeDir::Up);
  EXPECT_TRUE(popup.handleInput(input, [] {}));
  touch.touchPopup(popup, 0, [] {});
  EXPECT_EQ(selectedIndex, -1);
  EXPECT_TRUE(popup.isActive());

  touch.touchPopup(popup, 1, [] {});
  EXPECT_EQ(selectedIndex, page + 1);
}

TEST(OptionPopup, LongTextBelowTheTitleLeavesBothButtonsVisible) {
  GfxRenderer renderer;
  OptionPopup popup;
  const std::string text(30, '\n');
  popup.show("Question", std::vector<std::string>{"Cancel", "Confirm"}, 0, [](int) {},
             OptionPopup::Note{nullptr, text.c_str()});
  popup.setPrimaryOptionIndex(1);
  popup.render(renderer);
  const auto& sheet = GUI.getLastSheet();
  EXPECT_EQ(sheet.titleLines.size(), 1u);
  EXPECT_GT(sheet.noteLines.size(), 2u);
  EXPECT_EQ(sheet.rows.size(), 2u);
  EXPECT_GE(sheet.sheet.y, 0);
}

}  // namespace
