#include "QuickActionsActivity.h"

#include <HalGPIO.h>
#include <I18n.h>

#include <algorithm>
#include <iterator>

#include "AppCapabilities.h"
#include "CrossPointSettings.h"
#include "DeviceCapabilities.h"
#include "QuickActions.h"
#include "MappedInputManager.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "components/UIThemeTokens.h"
#include "components/UiAppHelpers.h"

namespace {
constexpr StrId triggerLabels[] = {
    StrId::STR_NONE_OPT,          StrId::STR_SHORT_PRESS_POWER,        StrId::STR_LONG_PRESS_POWER,
    StrId::STR_LONG_PRESS_BACK,   StrId::STR_LONG_PRESS_MENU_SHORTCUT, StrId::STR_POWER_BUTTON_CHORD,
    StrId::STR_TAP_HOME_SHORTCUT, StrId::STR_LONG_PRESS_HOME_SHORTCUT, StrId::STR_DOUBLE_TAP_HOME_SHORTCUT,
    StrId::STR_SIDE_BUTTON_CHORD};

std::string triggerLabel(const QuickActions::Trigger trigger) {
  const auto raw = static_cast<uint8_t>(trigger);
  if (raw < std::size(triggerLabels)) return I18N.get(triggerLabels[raw]);
  const bool up = trigger == QuickActions::Trigger::SideUpShort || trigger == QuickActions::Trigger::SideUpLong;
  const bool longPress = trigger == QuickActions::Trigger::SideUpLong || trigger == QuickActions::Trigger::SideDownLong;
  return std::string(up ? tr(STR_DIR_LEFT) : tr(STR_DIR_RIGHT)) + "/" + (up ? tr(STR_DIR_UP) : tr(STR_DIR_DOWN)) + " " +
         (longPress ? tr(STR_LONG_PRESS_ACTION) : tr(STR_SHORT_PWR_BTN));
}

std::vector<QuickActions::Trigger> availableTriggers() {
  std::vector<QuickActions::Trigger> triggers = {QuickActions::Trigger::None, QuickActions::Trigger::ShortPower,
                                                 QuickActions::Trigger::LongPower, QuickActions::Trigger::PowerUp};
#if CROSSINK_APP_CAP_TOUCH || CROSSINK_APP_DEVICE_X4CLASSIC || defined(SIMULATOR_DEVICE_X4_CLASSIC)
  if (deviceSupportsSideButtonChord(gpio)) {
    triggers.push_back(QuickActions::Trigger::UpDown);
  }
#endif
  triggers.push_back(QuickActions::Trigger::SideUpShort);
  triggers.push_back(QuickActions::Trigger::SideUpLong);
  triggers.push_back(QuickActions::Trigger::SideDownShort);
  triggers.push_back(QuickActions::Trigger::SideDownLong);
  if (gpio.hasHomeKey()) {
    triggers.push_back(QuickActions::Trigger::TapHome);
    triggers.push_back(QuickActions::Trigger::LongPressHome);
    triggers.push_back(QuickActions::Trigger::DoubleTapHome);
  }
#if CROSSINK_APP_CAP_TOUCH
  if (!gpio.hasTouch()) {
    triggers.push_back(QuickActions::Trigger::LongBack);
    triggers.push_back(QuickActions::Trigger::LongMenu);
  }
#else
  triggers.push_back(QuickActions::Trigger::LongBack);
  triggers.push_back(QuickActions::Trigger::LongMenu);
#endif
  return triggers;
}

std::vector<uint8_t> availableActions() {
  std::vector<uint8_t> actions;
  actions.reserve(QuickActions::shortcutActionOrder.size());
  for (const auto action : QuickActions::shortcutActionOrder) {
    const auto rawAction = static_cast<uint8_t>(action);
    if (QuickActions::isQuickActionSlotActionAvailable(rawAction)) actions.push_back(rawAction);
  }
  return actions;
}
std::string slotName(const uint8_t slot) {
  char name[32];
  snprintf(name, sizeof(name), tr(STR_QUICK_ACTION_NUMBER), slot + 1u);
  return name;
}
}  // namespace

#ifdef SIMULATOR
namespace QuickActionsActivityTest {
bool isTriggerAvailable(const QuickActions::Trigger trigger) {
  const auto triggers = availableTriggers();
  return std::find(triggers.begin(), triggers.end(), trigger) != triggers.end();
}
}  // namespace QuickActionsActivityTest
#endif

QuickActionsActivity::QuickActionsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : Activity("QuickActions", renderer, mappedInput),
      uiTarget(makeUiTarget(renderer)),
      app(uiTarget, uiTarget.deviceContext()) {}

void QuickActionsActivity::onEnter() {
  Activity::onEnter();
  popup.setDismissOnOutsideTouchDown(true);
  QuickActions::synchronize(SETTINGS);
  draftTrigger = static_cast<QuickActions::Trigger>(SETTINGS.quickActionsTrigger);
  std::copy_n(SETTINGS.quickActionSlots, draftSlots.size(), draftSlots.begin());
  const auto triggers = availableTriggers();
  if (std::find(triggers.begin(), triggers.end(), draftTrigger) == triggers.end()) {
    draftTrigger = QuickActions::Trigger::None;
  }
  selectedIndex = 0;
  topIndex = 0;
  uiReady = false;
  applySharedUiTheme(app, uiTarget);
  app.on(1, &QuickActionsActivity::onRowEvent, this);
  app.setScreen(&QuickActionsActivity::listScreen, this);
  requestUpdate();
}

void QuickActionsActivity::editShortcut() {
  const auto triggers = availableTriggers();
  std::vector<std::string> labels;
  labels.reserve(triggers.size());
  uint8_t current = 0;
  for (uint8_t i = 0; i < triggers.size(); ++i) {
    labels.emplace_back(triggerLabel(triggers[i]));
    if (triggers[i] == draftTrigger) current = i;
  }
  popup.show(StrId::STR_SHORTCUT, labels, current, [this, triggers](int selected) {
    if (selected < 0 || static_cast<size_t>(selected) >= triggers.size()) return;
    draftTrigger = triggers[selected];
    save();
  });
  requestUpdate();
}

void QuickActionsActivity::editSlot(uint8_t slot) {
  const auto actions = availableActions();
  std::vector<std::string> labels;
  labels.reserve(actions.size());
  std::transform(actions.begin(), actions.end(), std::back_inserter(labels),
                 [](const uint8_t action) { return I18N.get(QuickActions::actionLabel(action)); });
  const auto currentIt = std::find(actions.begin(), actions.end(), draftSlots[slot]);
  const uint8_t current = currentIt == actions.end() ? 0 : static_cast<uint8_t>(currentIt - actions.begin());
  popup.show(slotName(slot).c_str(), labels, current, [this, slot, actions](int selected) {
    if (selected < 0 || static_cast<size_t>(selected) >= actions.size()) return;
    draftSlots[slot] = actions[selected];
    save();
  });
  requestUpdate();
}

void QuickActionsActivity::openSelected() {
  if (selectedIndex == 0)
    editShortcut();
  else if (selectedIndex > 0 && selectedIndex < kRows)
    editSlot(static_cast<uint8_t>(selectedIndex - 1));
}

// Every choice is kept at once, like on the other settings pages.
void QuickActionsActivity::save() {
  QuickActions::applyTrigger(SETTINGS, draftTrigger);
  std::copy(draftSlots.begin(), draftSlots.end(), SETTINGS.quickActionSlots);
  SETTINGS.saveToFile();
  requestUpdate();
}

void QuickActionsActivity::onRowEvent(const freeink::ui::ActionEvent& event, void* user) {
  auto* self = static_cast<QuickActionsActivity*>(user);
  if (self->popup.isActive() || event.value < 0 || event.value >= kRows) return;
  self->selectedIndex = event.value;
  self->app.clearTapFlash();
  self->openSelected();
}

void QuickActionsActivity::loop() {
  if (popup.handleInput(mappedInput, [this] { requestUpdate(); })) return;
  if (TouchHeaderBackButton::wasTapped(mappedInput, renderer) ||
      mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    finish();
    return;
  }
  if (uiReady) {
    const auto snapshot = touchSnapshotFrom(mappedInput);
    if (snapshot.touchPressed || snapshot.touchReleased) {
      const auto event = app.route(snapshot);
      if (app.invalidated()) requestUpdate();
      if (event) return;
    }
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    openSelected();
    return;
  }
  const auto move = [this](const int index) {
    selectedIndex = index;
    topIndex = followListSelection(selectedIndex, topIndex, visibleRows, kRows);
    requestUpdate();
  };
  buttonNavigator.onNextRelease([this, &move] { move(ButtonNavigator::nextIndex(selectedIndex, kRows)); });
  buttonNavigator.onPreviousRelease([this, &move] { move(ButtonNavigator::previousIndex(selectedIndex, kRows)); });
}

void QuickActionsActivity::listScreen(UiApp::ScreenType& screen, void* user) {
  static_cast<QuickActionsActivity*>(user)->buildListScreen(screen);
}

void QuickActionsActivity::buildListScreen(UiApp::ScreenType& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.setContentMargin(
      freeink::ui::Insets{static_cast<int16_t>(metrics.topPadding + TouchHeaderBackButton::height(metrics, mappedInput)),
                          0, static_cast<int16_t>(metrics.buttonHintsHeight), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  rowLabels[0] = tr(STR_SHORTCUT);
  rowValues[0] = triggerLabel(draftTrigger);
  for (uint8_t i = 0; i < 5; ++i) {
    const uint8_t action = draftSlots[i];
    rowLabels[i + 1] = slotName(i);
    rowValues[i + 1] =
        QuickActions::isQuickActionSlotActionAvailable(action) ? I18N.get(QuickActions::actionLabel(action)) : "-";
  }
  for (int i = 0; i < kRows; ++i) {
    rowItems[i].label = rowLabels[i].c_str();
    rowItems[i].value = rowValues[i].c_str();
    rowItems[i].actionValue = static_cast<int16_t>(i);
    rowItems[i].picker = true;
  }

  freeink::ui::ListProps props;
  props.items = rowItems;
  props.count = kRows;
  props.selectedIndex = static_cast<int16_t>(selectedIndex);
  props.action = 1;
  props.inputMask = freeink::ui::InputTouch;
  props.valueInset = 8;
  props.labelText = screen.theme().bodyText;
  const auto rows = configureUiList(props, screen.theme(), screen.body());
  visibleRows = rows > 0 ? rows : 1;
  topIndex = scrollListBy(topIndex, 0, visibleRows, kRows);
  props.topIndex = static_cast<uint16_t>(topIndex);
  screen.list(props);
}

void QuickActionsActivity::render(RenderLock&&) {
  if (popup.processRender(renderer, mappedInput)) return;
  renderer.clearScreen();
  const Rect header = TouchHeaderBackButton::headerRect(renderer, mappedInput);
  if (mappedInput.hasTouchHardware()) {
    TouchHeaderBackButton::draw(renderer, uiTarget, header, tr(STR_QUICK_ACTIONS), false);
  } else {
    GUI.drawHeader(renderer, header, tr(STR_QUICK_ACTIONS));
  }
  uiReady = false;
  app.render();
  uiReady = true;
  const auto labels =
      mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
