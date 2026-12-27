#pragma once

#include <FreeInkApp.h>
#include <FreeInkUIGfxRenderer.h>

#include <array>
#include <atomic>
#include <string>

#include "QuickActions.h"
#include "activities/Activity.h"
#include "components/OptionPopup.h"
#include "util/ButtonNavigator.h"

class QuickActionsActivity final : public Activity {
  using UiApp = freeink::ui::FreeInkApp<16, 4>;

  static constexpr int kRows = 6;  // the shortcut, then five action slots

  OptionPopup popup;
  ButtonNavigator buttonNavigator;
  QuickActions::Trigger draftTrigger = QuickActions::Trigger::None;
  std::array<uint8_t, 5> draftSlots{};
  int selectedIndex = 0;
  int topIndex = 0;
  int visibleRows = 1;

  freeink::ui::GfxRendererTarget uiTarget;
  UiApp app;
  std::atomic<bool> uiReady{false};
  freeink::ui::ListItem rowItems[kRows]{};
  std::array<std::string, kRows> rowLabels;
  std::array<std::string, kRows> rowValues;

  void editShortcut();
  void editSlot(uint8_t slot);
  void openSelected();
  void save();
  static void listScreen(UiApp::ScreenType& screen, void* user);
  static void onRowEvent(const freeink::ui::ActionEvent& event, void* user);
  void buildListScreen(UiApp::ScreenType& screen);

 public:
  QuickActionsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

#ifdef SIMULATOR
namespace QuickActionsActivityTest {
bool isTriggerAvailable(QuickActions::Trigger trigger);
}
#endif
