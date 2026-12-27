#include "FrontlightPanelActivity.h"

#include <SpeedLog.h>

#include <CrossInkHalFrontlight.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Memory.h>

#include <WiFi.h>

#include <algorithm>
#include <cstdio>

#include "CrossPointSettings.h"
#include "GlobalActions.h"
#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"
#include "activities/home/BookActions.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/settings/SettingsActivity.h"
#include "components/DrawerHandle.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "components/UIThemeTokens.h"
#include "components/UiAppHelpers.h"
#include "components/icons/varaghIcons.h"
#include "network/OnlineWifi.h"
#include "network/WifiUtils.h"
#include "util/FrontlightNight.h"

namespace fui = freeink::ui;

namespace {
constexpr fui::ActionId ACTION_BRIGHTNESS = 1;
constexpr fui::ActionId ACTION_WARMTH = 2;
constexpr fui::ActionId ACTION_BRIGHTNESS_STEP = 4;
constexpr fui::ActionId ACTION_WARMTH_STEP = 5;
constexpr fui::ActionId ACTION_DISMISS = 7;
constexpr fui::ActionId ACTION_CC_BUTTON = 8;

// Control Center layout (design C). The card starts below the battery row,
// which ends at y 26 in every theme.
constexpr int CC_CARD_TOP = 34;
constexpr int CC_CARD_SIDE = 12;
constexpr int CC_CARD_PAD = 22;
constexpr int CC_CARD_RADIUS = 28;
// Both sliders are the same: a name and number line, then - icon, track, icon, +.
constexpr int CC_SLIDER_H = 44;
constexpr int CC_LABEL_GAP = 4;
constexpr int CC_KNOB_D = 34;
constexpr int CC_STEP_D = 40;  // round - / + buttons beside the sliders
constexpr int CC_STEP_GAP = 8;
constexpr int CC_TRACK_H = 12;  // thin track under the knobs
constexpr int CC_SLIDER_GAP = 16;
constexpr int CC_ICON = 24;
constexpr int CC_BUTTONS_GAP = 26;
constexpr int CC_PILL_W = 92;
constexpr int CC_PILL_H = 60;
constexpr int CC_ROW_PITCH = 112;  // pill + two lines of label + gap
constexpr int CC_GRABBER_BAND = 24;

const freeink::Icon* controlButtonIcon(const uint8_t button, const bool on) {
  switch (button) {
    case CrossPointSettings::CC_TAP_TO_LOOK_UP: return &icon_v_dictionary_24;
    case CrossPointSettings::CC_WIFI: return &icon_v_wifi_24;
    case CrossPointSettings::CC_DARK: return &icon_v_contrast_24;
    case CrossPointSettings::CC_TOUCH_LOCK: return &icon_v_lock_24;
    case CrossPointSettings::CC_LIGHT: return on ? &icon_v_bulb_on_24 : &icon_v_bulb_24;
    case CrossPointSettings::CC_NIGHT_LIGHT: return &icon_v_moon_24;
    case CrossPointSettings::CC_GUIDE_DOTS: return &icon_v_more_24;
    case CrossPointSettings::CC_FOCUS_READING: return &icon_v_text_size_24;
    case CrossPointSettings::CC_REFRESH: return &icon_v_refresh_24;
    case CrossPointSettings::CC_SYNC: return &icon_v_sync_24;
    case CrossPointSettings::CC_SLEEP: return &icon_v_power_24;
    case CrossPointSettings::CC_SETTINGS: return &icon_v_gear_24;
    case CrossPointSettings::CC_READING_STATS: return &icon_v_stats_24;
    case CrossPointSettings::CC_LIBRARY: return &icon_v_library_24;
    case CrossPointSettings::CC_APPS: return &icon_v_apps_24;
    case CrossPointSettings::CC_FILE_TRANSFER: return &icon_v_transfer_24;
    case CrossPointSettings::CC_ROTATE: return &icon_v_rotate_24;
    default: return nullptr;
  }
}

StrId controlButtonLabel(const uint8_t button) {
  static constexpr StrId LABELS[] = {
      StrId::STR_CC_EMPTY,       StrId::STR_CC_TAP_TO_LOOK_UP, StrId::STR_CC_WIFI,
      StrId::STR_CC_DARK,        StrId::STR_CC_TOUCH_LOCK,     StrId::STR_CC_LIGHT,
      StrId::STR_CC_NIGHT_LIGHT, StrId::STR_CC_GUIDE_DOTS,     StrId::STR_CC_FOCUS_READING,
      StrId::STR_CC_REFRESH,     StrId::STR_CC_SYNC,           StrId::STR_CC_SLEEP,
      StrId::STR_CC_SETTINGS,    StrId::STR_CC_READING_STATS,  StrId::STR_CC_LIBRARY,
      StrId::STR_CC_APPS,        StrId::STR_CC_FILE_TRANSFER,  StrId::STR_CC_ROTATE};
  return button < CrossPointSettings::CONTROL_CENTER_BUTTON_COUNT ? LABELS[button] : StrId::STR_CC_EMPTY;
}

uint8_t percentFromPermille(const int16_t permille) {
  int value = (static_cast<int>(permille) * 100 + 500) / 1000;
  if (value < 0) value = 0;
  if (value > 100) value = 100;
  return static_cast<uint8_t>(value);
}

}  // namespace

FrontlightPanelActivity::FrontlightPanelActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                 FrontlightPanelContext context)
    : Activity("FrontlightPanel", renderer, mappedInput),
      context(std::move(context)),
      drawerState(this->context.drawerState),
      uiTarget(makeUiTarget(renderer)),
      app(uiTarget, uiTarget.deviceContext()) {}

void FrontlightPanelActivity::onEnter() {
  Activity::onEnter();

  // The HAL is the live source of truth; SETTINGS only mirrors it for boot.
  brightness = Frontlight.brightness();
  warmth = Frontlight.warmth();
  lightOn = Frontlight.isOn();
  initialInversion = SETTINGS.screenInverted;
  initialTouchscreenDisabled = SETTINGS.disableReaderTouchscreen;
  pendingTouchscreenDisabled = initialTouchscreenDisabled;
  mappedInput.setReaderTouchscreenOverride(true);

  uiReady = false;
  applySharedUiTheme(app, uiTarget);
  app.on(ACTION_BRIGHTNESS, &FrontlightPanelActivity::onBrightnessEvent, this);
  app.on(ACTION_WARMTH, &FrontlightPanelActivity::onWarmthEvent, this);
  app.on(ACTION_BRIGHTNESS_STEP, &FrontlightPanelActivity::onBrightnessStepEvent, this);
  app.on(ACTION_WARMTH_STEP, &FrontlightPanelActivity::onWarmthStepEvent, this);
  app.on(ACTION_DISMISS, &FrontlightPanelActivity::onDismissEvent, this);
  app.on(ACTION_CC_BUTTON, &FrontlightPanelActivity::onControlButtonEvent, this);
  app.setScreen([](UiApp::ScreenType& screen, void* user) {
    static_cast<FrontlightPanelActivity*>(user)->buildControlCenter(screen);
  }, this);
  requestUpdate();
}

void FrontlightPanelActivity::onExit() {
  // Debounced persistence: one SPIFFS write on close, never per slider tick.
  const bool inversionChanged = initialInversion != static_cast<bool>(SETTINGS.screenInverted);
  const bool touchscreenChanged = initialTouchscreenDisabled != pendingTouchscreenDisabled;
  SETTINGS.disableReaderTouchscreen = pendingTouchscreenDisabled ? 1 : 0;
  const bool frontlightChanged = SETTINGS.frontlightBrightness != brightness || SETTINGS.frontlightWarmth != warmth ||
                                 SETTINGS.frontlightOn != (lightOn ? 1 : 0);
  if (frontlightChanged || inversionChanged || touchscreenChanged || settingsDirty) {
    SETTINGS.frontlightBrightness = brightness;
    SETTINGS.frontlightWarmth = warmth;
    SETTINGS.frontlightOn = lightOn ? 1 : 0;
    // The drawer can be opened over a dictionary or another reader child.
    // Find the owning reader so its per-book values stay out of the global file.
    activityManager.persistGlobalSettings();
  }
  mappedInput.setReaderTouchscreenOverride(false);
  Activity::onExit();
}

void FrontlightPanelActivity::onExternalFrontlightChange() {
  brightness = Frontlight.brightness();
  warmth = Frontlight.warmth();
  lightOn = Frontlight.isOn();
  requestUpdate();
}

void FrontlightPanelActivity::onBrightnessEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<FrontlightPanelActivity*>(user);
  if (event.dragPermille < 0) return;
  const uint8_t next = lightPercentFromPermille(travelPermille(event.dragPermille, self->lightSliderW, CC_KNOB_D));
  if (next != self->brightness) {
    self->brightness = next;
    Frontlight.setBrightness(next);
    self->sliderMoved = true;
  }
  // Adjusting brightness while off is an obvious "I want light" intent.
  if (!self->lightOn) {
    self->lightOn = true;
    Frontlight.setOn(true);
    self->sliderMoved = true;
  }
}

void FrontlightPanelActivity::onWarmthEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<FrontlightPanelActivity*>(user);
  if (event.dragPermille < 0) return;
  const uint8_t next = percentFromPermille(travelPermille(event.dragPermille, self->warmthSliderW, CC_KNOB_D));
  if (next == self->warmth) return;
  self->warmth = next;
  Frontlight.setWarmth(next);
  self->sliderMoved = true;
}

void FrontlightPanelActivity::onBrightnessStepEvent(const fui::ActionEvent& event, void* user) {
  // Always 1 %: the steps are for exact adjustment. The new number is the
  // feedback; a grey tap flash would cost two more screen refreshes per tap.
  auto* self = static_cast<FrontlightPanelActivity*>(user);
  self->app.clearTapFlash();
  self->adjustBrightness(event.value);
}

void FrontlightPanelActivity::onWarmthStepEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<FrontlightPanelActivity*>(user);
  self->app.clearTapFlash();
  self->adjustWarmth(event.value);
}

void FrontlightPanelActivity::onControlButtonEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<FrontlightPanelActivity*>(user);
  self->activateControlButton(SETTINGS.controlCenterSlot(event.value), event.longPress);
}

void FrontlightPanelActivity::onDismissEvent(const fui::ActionEvent&, void* user) {
  static_cast<FrontlightPanelActivity*>(user)->close();
}

void FrontlightPanelActivity::adjustBrightness(const int delta) {
  int next = static_cast<int>(brightness) + delta;
  if (next < 0) next = 0;
  if (next > 100) next = 100;
  if (next == brightness) return;
  brightness = static_cast<uint8_t>(next);
  Frontlight.setBrightness(brightness);
  if (!lightOn) {
    lightOn = true;
    Frontlight.setOn(true);
  }
  requestUpdate();
}

void FrontlightPanelActivity::adjustWarmth(const int delta) {
  int next = static_cast<int>(warmth) + delta;
  if (next < 0) next = 0;
  if (next > 100) next = 100;
  if (next == warmth) return;
  warmth = static_cast<uint8_t>(next);
  Frontlight.setWarmth(warmth);
  requestUpdate();
}

void FrontlightPanelActivity::toggleLight() {
  lightOn = !lightOn;
  Frontlight.fadeOn(lightOn);
  requestUpdate();
}

void FrontlightPanelActivity::toggleReaderTouchscreen() {
  pendingTouchscreenDisabled = !pendingTouchscreenDisabled;
  {
    RenderLock lock;
    BookActions::drawToast(renderer,
                           pendingTouchscreenDisabled ? tr(STR_TOUCHSCREEN_DISABLED) : tr(STR_TOUCHSCREEN_ENABLED));
  }
  delay(1000);
  requestUpdate();
}

void FrontlightPanelActivity::close() {
  FrontlightPanelResult result;
  result.state = drawerState;
  result.activeEpub = context.activeEpub;
  result.ttfRenderingChanged = ttfRenderingChanged;
  result.bookPath = context.bookPath;
  setResult(ActivityResult(std::move(result)));
  finish();
}

void FrontlightPanelActivity::openReadingStats() {
  if (!context.showReadingStatsAction || !SETTINGS.shouldTrackReadingStats()) return;
  if (!context.readingStatsActivity && context.sourceActivity) {
    context.readingStatsActivity = context.sourceActivity->createFrontlightReadingStatsActivity();
  }
  if (!context.readingStatsActivity) return;
  startActivityForResult(std::move(context.readingStatsActivity), [this](const ActivityResult&) { close(); });
}

void FrontlightPanelActivity::openGlobalSettings() {
  // A drawer over Settings must not end the outer screen's edit session.
  const bool startedGlobalEdit = activityManager.beginGlobalSettingsEdit();
  auto settings = makeUniqueNoThrow<SettingsActivity>(renderer, mappedInput, true, true);
  if (!settings) {
    LOG_ERR("LIGHT", "OOM opening Settings from frontlight panel");
    if (startedGlobalEdit) activityManager.endGlobalSettingsEdit();
    return;
  }
  startActivityForResult(std::move(settings), [this, startedGlobalEdit](const ActivityResult& result) {
    if (const auto* options = std::get_if<TtfRenderOptionsResult>(&result.data)) {
      ttfRenderingChanged = ttfRenderingChanged || options->activeFamilyChanged;
    }
    if (startedGlobalEdit) activityManager.endGlobalSettingsEdit();
    close();
  });
}

void FrontlightPanelActivity::openSyncDialog() {
  static constexpr std::array<StrId, 3> OPTIONS = {StrId::STR_SYNC_PROGRESS, StrId::STR_NEARBY_POSITION_SYNC,
                                                   StrId::STR_SEND_NEARBY_BOOK};
  drawerState.syncDialogOpen = true;
  const bool canSyncBookProgress = context.activeEpub;
  const bool canSendBook = !context.bookPath.empty();
  optionPopup.show(StrId::STR_SYNC_AND_TRANSFER, OPTIONS.data(), OPTIONS.size(), canSyncBookProgress ? 0 : 2,
                   [this](const int index) {
                     drawerState.syncDialogOpen = false;
                     FrontlightPanelResult panelResult;
                     panelResult.state = drawerState;
                     panelResult.activeEpub = context.activeEpub;
                     panelResult.bookPath = context.bookPath;
                     if (index == 0) panelResult.action = FrontlightPanelAction::SyncProgress;
                     if (index == 1) panelResult.action = FrontlightPanelAction::NearbyPositionSync;
                     if (index == 2) panelResult.action = FrontlightPanelAction::SendNearbyBook;
                     setResult(ActivityResult(std::move(panelResult)));
                     finish();
                   });
  optionPopup.setDisabledOptions({!canSyncBookProgress, !canSyncBookProgress, !canSendBook});
  optionPopup.setCancelCallback([this] { closeSyncDialog(); });
  optionPopup.setActions({&icon_v_sync_32, &icon_v_transfer_32, &icon_v_transfer_32});
  requestUpdate();
}

void FrontlightPanelActivity::closeSyncDialog() {
  drawerState.syncDialogOpen = false;
  close();
}

bool FrontlightPanelActivity::handleHomeGesture() {
  if (context.activeReaderBook) {
    activityManager.goHome();
    return true;
  }
  close();
  return true;
}

void FrontlightPanelActivity::loop() {
  if (optionPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return;

  // A power-button shortcut can change the light globally while this panel is
  // open. Keep the panel's state and eventual persistence in sync.
  if (lightOn != Frontlight.isOn()) {
    lightOn = Frontlight.isOn();
    requestUpdate();
  }

  if (DrawerHandle::wasDismissSwipe(mappedInput, drawerHandleRect, fui::SheetEdge::Top)) {
    close();
    return;
  }

  fui::InputSnapshot snap{};
  if (uiReady) {
    snap = touchSnapshotFrom(mappedInput);
    if (snap.touchPressed || snap.touchHeld || snap.touchReleased) {
      sliderMoved = false;
      const auto event = app.route(snap);
      // Each frame is a ~250 ms panel refresh: a finger jitter that left the
      // value as it was must not queue one.
      const bool idleDrag = event && event.dragPermille >= 0 && !sliderMoved;
      if (app.invalidated() && !idleDrag) {
        if (event) lastInputMs = millis();
        requestUpdate();
      }
      if (event) {
        if (event.dragPermille >= 0) draggingSlider = true;
        return;
      }
    }
    if (draggingSlider) {
      // Drag ended (possibly off the slider): swallow the release's swipe so
      // it can't double as the left-edge back gesture and close the panel.
      if (!snap.touchHeld) draggingSlider = false;
      return;
    }
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    close();
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    toggleLight();
    return;
  }

  buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Left},
                                       [this] { adjustBrightness(-1); });
  buttonNavigator.onPressAndContinuous({MappedInputManager::Button::Right},
                                       [this] { adjustBrightness(1); });
}

void FrontlightPanelActivity::render(RenderLock&&) {
  // Overlay drop-down: keep the framebuffer content (the reader/menu we opened
  // over) intact below the panel; only the top third is repainted. No full
  // clearScreen — same as the theme popups draw over the current frame.
  panelBottom = controlCenterBottom();
  uiReady = false;
  // Status row (clock, battery) on white, then the card below it. The theme
  // header's title lane and rule fall under the card's backdrop and vanish.
  const int width = renderer.getScreenWidth();
  renderer.fillRect(0, 0, width, panelBottom + 6, false);
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, TouchHeaderBackButton::height(metrics, mappedInput)},
                 "", nullptr, false);
  renderer.fillRect(0, CC_CARD_TOP - 4, width, panelBottom + 10 - CC_CARD_TOP, false);
  const uint32_t frameStartMs = millis();
#ifndef SIMULATOR
  const uint32_t panelStartUs = HalDisplay::panelTimeUs();
#endif
  renderer.setSmoothRoundEnds(true);
  app.render();
  renderer.setSmoothRoundEnds(false);
  uiReady = true;
  if (optionPopup.isActive()) optionPopup.render(renderer);
  renderer.displayBuffer();
#ifndef SIMULATOR
  const auto panelMs = static_cast<int32_t>((HalDisplay::panelTimeUs() - panelStartUs) / 1000U);
#else
  const int32_t panelMs = -1;
#endif
  const uint32_t sinceInput = frameStartMs - lastInputMs;
  SpeedLog::recordNamed("cc.frame", millis() - frameStartMs,
                        lastInputMs != 0 && sinceInput < 5000 ? static_cast<int32_t>(sinceInput) : -1, panelMs);
  lastInputMs = 0;
}

// ---------------------------------------------------------------------------
// VARAGH Control Center (design C): a calm card with the light and warmth
// sliders and eight buttons the reader picks in Settings > Controls.

// Buttons in use: empty slots are skipped and the rest close up, four a row.
int FrontlightPanelActivity::controlButtonCount() const {
  int count = 0;
  for (int slot = 0; slot < CrossPointSettings::CONTROL_CENTER_SLOTS; ++slot) {
    count += SETTINGS.controlCenterSlot(slot) != CrossPointSettings::CC_EMPTY ? 1 : 0;
  }
  return count;
}

int FrontlightPanelActivity::controlCenterBottom() const {
  const int block = renderer.getLineHeight(UI_10_FONT_ID) + CC_LABEL_GAP + CC_SLIDER_H;
  int y = CC_CARD_TOP + CC_CARD_PAD + block;
  if (Frontlight.hasColorTemperature()) y += CC_SLIDER_GAP + block;
  // The card is only as tall as the rows of buttons it shows (none, one or two).
  const int rows = (controlButtonCount() + 3) / 4;
  if (rows > 0) y += CC_BUTTONS_GAP + CC_ROW_PITCH * rows - 10;  // a row's label ends 10 px before the next pitch
  return y + CC_GRABBER_BAND;
}

bool FrontlightPanelActivity::controlButtonOn(const uint8_t button) const {
  switch (button) {
    case CrossPointSettings::CC_TAP_TO_LOOK_UP:
      return SETTINGS.tapToLookUp != 0;
    case CrossPointSettings::CC_WIFI:
      return OnlineWifi::manualOn();
    case CrossPointSettings::CC_DARK:
      return SETTINGS.screenInverted != 0;
    case CrossPointSettings::CC_TOUCH_LOCK:
      return pendingTouchscreenDisabled;
    case CrossPointSettings::CC_LIGHT:
      return lightOn;
    case CrossPointSettings::CC_NIGHT_LIGHT:
      return FrontlightNight::isNight();
    case CrossPointSettings::CC_GUIDE_DOTS:
      return SETTINGS.guideReadingEnabled != 0;
    case CrossPointSettings::CC_FOCUS_READING:
      return SETTINGS.focusReadingEnabled != 0;
    default:
      return false;
  }
}

bool FrontlightPanelActivity::controlButtonEnabled(const uint8_t button) const {
  switch (button) {
    case CrossPointSettings::CC_EMPTY:
      return false;
    case CrossPointSettings::CC_READING_STATS:
      return context.showReadingStatsAction && SETTINGS.shouldTrackReadingStats();
    case CrossPointSettings::CC_ROTATE:
      return context.activeEpub;
    default:
      return true;
  }
}

// A thin track, black up to the knob and outlined after it, under a round
// white knob. Solid black and white only: no grey dots for the e-ink to blur.
void FrontlightPanelActivity::drawThinSlider(const int left, const int right, const int midY, const int knobX,
                                             const int knobD) const {
  const int top = midY - CC_TRACK_H / 2;
  renderer.drawRoundedRect(left, top, right - left, CC_TRACK_H, 2, CC_TRACK_H / 2, true);
  if (knobX > left) renderer.fillRoundedRect(left, top, knobX - left, CC_TRACK_H, CC_TRACK_H / 2, Color::Black);
  renderer.fillRoundedRect(knobX - knobD / 2, midY - knobD / 2, knobD, knobD, knobD / 2, Color::White);
  renderer.drawRoundedRect(knobX - knobD / 2, midY - knobD / 2, knobD, knobD, 2, knobD / 2, true);
}

void FrontlightPanelActivity::buildControlCenter(UiApp::ScreenType& screen) {
  auto& target = screen.target();
  const int width = renderer.getScreenWidth();
  const int x0 = CC_CARD_SIDE;
  const int x1 = width - CC_CARD_SIDE;
  const int cardBottom = panelBottom;

  // Card: a soft dotted shadow, white body, 2 px rim.
  renderer.fillRoundedRect(x0 + 3, CC_CARD_TOP + 4, x1 - x0, cardBottom - CC_CARD_TOP, CC_CARD_RADIUS,
                           Color::LightGray);
  renderer.fillRoundedRect(x0, CC_CARD_TOP, x1 - x0, cardBottom - CC_CARD_TOP, CC_CARD_RADIUS, Color::White);
  renderer.drawRoundedRect(x0, CC_CARD_TOP, x1 - x0, cardBottom - CC_CARD_TOP, 2, CC_CARD_RADIUS, true);

  // Taps outside the card close it; the grabber band closes it too.
  const int screenH = renderer.getScreenHeight();
  screen.frame().hit(fui::Rect{0, static_cast<int16_t>(cardBottom + 6), static_cast<int16_t>(width),
                               static_cast<int16_t>(screenH - cardBottom - 6)},
                     ACTION_DISMISS, 0, fui::InputTouch);
  drawerHandleRect = fui::Rect{static_cast<int16_t>(width / 2 - 60), static_cast<int16_t>(cardBottom - CC_GRABBER_BAND),
                               120, CC_GRABBER_BAND};
  screen.frame().hit(drawerHandleRect, ACTION_DISMISS, 0, fui::InputTouch);
  renderer.fillRoundedRect(width / 2 - 24, cardBottom - 14, 48, 5, 2, Color::Black);

  // Brightness and warmth, built the same way. The number has its own place
  // on the line above, so it never meets the knob.
  const int left = x0 + CC_CARD_PAD;
  const int right = x1 - CC_CARD_PAD;
  const int labelH = renderer.getLineHeight(UI_10_FONT_ID);
  int y = CC_CARD_TOP + CC_CARD_PAD;
  const auto addSlider = [&](const char* name, const uint8_t value, const int permille, const freeink::Icon& low,
                             const freeink::Icon& high, const fui::ActionId sliderAction,
                             const fui::ActionId stepAction, int& sliderWidth) {
    renderer.drawText(UI_10_FONT_ID, left + 4, y, name);
    char percent[8];
    std::snprintf(percent, sizeof(percent), "%u%%", static_cast<unsigned>(value));
    renderer.drawText(UI_10_FONT_ID, right - 4 - renderer.getTextWidth(UI_10_FONT_ID, percent, EpdFontFamily::BOLD), y,
                      percent, true, EpdFontFamily::BOLD);
    y += labelH + CC_LABEL_GAP;
    const int midY = y + CC_SLIDER_H / 2;
    for (const int side : {-1, +1}) {
      const int bx = side < 0 ? left : right - CC_STEP_D;
      renderer.fillRoundedRect(bx, midY - CC_STEP_D / 2, CC_STEP_D, CC_STEP_D, CC_STEP_D / 2, Color::White);
      renderer.drawRoundedRect(bx, midY - CC_STEP_D / 2, CC_STEP_D, CC_STEP_D, 2, CC_STEP_D / 2, true);
      target.bitmap(fui::Rect{static_cast<int16_t>(bx + (CC_STEP_D - CC_ICON) / 2),
                              static_cast<int16_t>(midY - CC_ICON / 2), CC_ICON, CC_ICON},
                    fui::bitmapFromIcon(side < 0 ? icon_v_minus_24 : icon_v_plus_24), fui::BitmapMode::Center);
      screen.frame().hit(fui::Rect{static_cast<int16_t>(bx - 8), static_cast<int16_t>(y - 4),
                                   static_cast<int16_t>(CC_STEP_D + 16), static_cast<int16_t>(CC_SLIDER_H + 8)},
                         stepAction, static_cast<int16_t>(side), fui::InputTouch);
    }
    const int lowX = left + CC_STEP_D + CC_STEP_GAP;
    const int highX = right - CC_STEP_D - CC_STEP_GAP - CC_ICON;
    target.bitmap(fui::Rect{static_cast<int16_t>(lowX), static_cast<int16_t>(midY - CC_ICON / 2), CC_ICON, CC_ICON},
                  fui::bitmapFromIcon(low), fui::BitmapMode::Center);
    target.bitmap(fui::Rect{static_cast<int16_t>(highX), static_cast<int16_t>(midY - CC_ICON / 2), CC_ICON, CC_ICON},
                  fui::bitmapFromIcon(high), fui::BitmapMode::Center);
    const int trackL = lowX + CC_ICON + 8;
    const int trackR = highX - 8;
    // The knob covers each end of the track at 0 % and 100 %.
    drawThinSlider(trackL, trackR, midY, trackL + CC_KNOB_D / 2 + (trackR - trackL - CC_KNOB_D) * permille / 1000,
                   CC_KNOB_D);
    sliderWidth = trackR - trackL;
    screen.frame().hit(fui::Rect{static_cast<int16_t>(trackL), static_cast<int16_t>(y - 4),
                                 static_cast<int16_t>(sliderWidth), static_cast<int16_t>(CC_SLIDER_H + 8)},
                       sliderAction, 0, fui::InputTouch | fui::InputDrag);
    y += CC_SLIDER_H;
  };
  addSlider(tr(STR_BRIGHTNESS), brightness, lightPermilleFromPercent(brightness), icon_v_bulb_24, icon_v_bulb_on_24,
            ACTION_BRIGHTNESS, ACTION_BRIGHTNESS_STEP, lightSliderW);
  if (Frontlight.hasColorTemperature()) {
    y += CC_SLIDER_GAP;
    addSlider(tr(STR_WARMTH), warmth, warmth * 10, icon_v_snowflake_24, icon_v_flame_on_24, ACTION_WARMTH,
              ACTION_WARMTH_STEP, warmthSliderW);
  }

  // Eight buttons in two rows: black when switched on, label underneath.
  y += CC_BUTTONS_GAP;
  const int columnW = (x1 - x0 - 24) / 4;
  int shownIndex = 0;
  for (int slot = 0; slot < CrossPointSettings::CONTROL_CENTER_SLOTS; ++slot) {
    const uint8_t button = SETTINGS.controlCenterSlot(slot);
    const bool on = controlButtonOn(button);
    const freeink::Icon* icon = controlButtonIcon(button, on);
    if (!icon) continue;
    const bool enabled = controlButtonEnabled(button);
    const int position = shownIndex++;
    const int cx = x0 + 12 + columnW * (position % 4) + columnW / 2;
    const int top = y + CC_ROW_PITCH * (position / 4);
    const int pillX = cx - CC_PILL_W / 2;
    if (on) {
      renderer.fillRoundedRect(pillX, top, CC_PILL_W, CC_PILL_H, CC_PILL_H / 2, Color::Black);
    } else {
      // Not available here (no book open): lightly dotted.
      renderer.fillRoundedRect(pillX, top, CC_PILL_W, CC_PILL_H, CC_PILL_H / 2,
                               enabled ? Color::White : Color::LightGray);
      renderer.drawRoundedRect(pillX, top, CC_PILL_W, CC_PILL_H, 1, CC_PILL_H / 2, true);
    }
    target.bitmap(fui::Rect{static_cast<int16_t>(cx - CC_ICON / 2),
                            static_cast<int16_t>(top + (CC_PILL_H - CC_ICON) / 2), CC_ICON, CC_ICON},
                  fui::bitmapFromIcon(*icon), fui::BitmapMode::Center,
                  fui::Paint::solid(on ? fui::Color::White : fui::Color::Black));
    const auto style = on ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    // A long name takes a second line rather than losing its end.
    const auto lines = renderer.wrappedText(SMALL_FONT_ID, I18N.get(controlButtonLabel(button)), columnW - 4, 2, style);
    int lineY = top + CC_PILL_H + 6;
    for (const auto& line : lines) {
      const int lw = renderer.getTextWidth(SMALL_FONT_ID, line.c_str(), style);
      renderer.drawText(SMALL_FONT_ID, cx - lw / 2, lineY, line.c_str(), true, style);
      lineY += renderer.getLineHeight(SMALL_FONT_ID) - 2;
    }
    if (enabled) {
      screen.frame().hit(fui::Rect{static_cast<int16_t>(cx - columnW / 2), static_cast<int16_t>(top - 4),
                                   static_cast<int16_t>(columnW), static_cast<int16_t>(CC_ROW_PITCH - 8)},
                         ACTION_CC_BUTTON, static_cast<int16_t>(slot), fui::InputTouch | fui::InputLongPress);
    }
  }
}

void FrontlightPanelActivity::toggleNightLight() {
  FrontlightNight::setNight(!FrontlightNight::isNight());
  brightness = Frontlight.brightness();
  warmth = Frontlight.warmth();
  settingsDirty = true;
  requestUpdate();
}

void FrontlightPanelActivity::openWifiList() {
  // No auto-connect: hold means "show me the networks".
  auto list = makeUniqueNoThrow<WifiSelectionActivity>(renderer, mappedInput, false);
  if (!list) return;
  startActivityForResult(std::move(list), [this](const ActivityResult&) {
    if (hasActiveStationWifiConnection()) {
      // Connected from the list: keep it, as the Wi-Fi button does.
      OnlineWifi::adoptConnection();
    } else if (!OnlineWifi::manualOn() && WiFi.getMode() != WIFI_MODE_NULL) {
      WiFi.disconnect(false);
      delay(30);
      WiFi.mode(WIFI_OFF);
    }
    requestUpdate();
  });
}

void FrontlightPanelActivity::finishWithAction(const FrontlightPanelAction action) {
  FrontlightPanelResult result;
  result.state = drawerState;
  result.activeEpub = context.activeEpub;
  result.bookPath = context.bookPath;
  result.action = action;
  setResult(ActivityResult(std::move(result)));
  finish();
}

void FrontlightPanelActivity::activateControlButton(const uint8_t button, const bool longPress) {
  if (!controlButtonEnabled(button)) return;
  switch (button) {
    case CrossPointSettings::CC_TAP_TO_LOOK_UP:
      SETTINGS.tapToLookUp = SETTINGS.tapToLookUp ? 0 : 1;
      settingsDirty = true;
      requestUpdate();
      return;
    case CrossPointSettings::CC_WIFI:
      if (longPress) {
        openWifiList();
        return;
      }
      OnlineWifi::setManual(!OnlineWifi::manualOn());
      requestUpdate();
      return;
    case CrossPointSettings::CC_DARK:
      SETTINGS.screenInverted = SETTINGS.screenInverted ? 0 : 1;
      display.setInverted(SETTINGS.screenInverted != 0);
      requestUpdate();
      return;
    case CrossPointSettings::CC_TOUCH_LOCK:
      toggleReaderTouchscreen();
      return;
    case CrossPointSettings::CC_LIGHT:
      toggleLight();
      return;
    case CrossPointSettings::CC_NIGHT_LIGHT:
      toggleNightLight();
      return;
    case CrossPointSettings::CC_GUIDE_DOTS:
    case CrossPointSettings::CC_FOCUS_READING: {
      const bool dots = button == CrossPointSettings::CC_GUIDE_DOTS;
      if (context.activeEpub) {
        // A book keeps these per book: its reader toggles, saves and lays out.
        finishWithAction(dots ? FrontlightPanelAction::ToggleGuideDots : FrontlightPanelAction::ToggleFocusReading);
        return;
      }
      uint8_t& value = dots ? SETTINGS.guideReadingEnabled : SETTINGS.focusReadingEnabled;
      value = value ? 0 : 1;
      settingsDirty = true;
      requestUpdate();
      return;
    }
    case CrossPointSettings::CC_REFRESH:
      display.fullRefreshNext();
      close();
      return;
    case CrossPointSettings::CC_SYNC:
      openSyncDialog();
      return;
    case CrossPointSettings::CC_SLEEP:
      // The power button's own routine: goToSleep() alone only draws the
      // sleep screen (and replaced this panel mid-loop), it never slept.
      enterDeepSleep();
      return;
    case CrossPointSettings::CC_SETTINGS:
      openGlobalSettings();
      return;
    case CrossPointSettings::CC_READING_STATS:
      openReadingStats();
      return;
    case CrossPointSettings::CC_LIBRARY:
      activityManager.goToLibrary();
      return;
    case CrossPointSettings::CC_APPS:
      activityManager.goToApps();
      return;
    case CrossPointSettings::CC_FILE_TRANSFER:
      activityManager.goToFileTransfer(context.bookPath);
      return;
    case CrossPointSettings::CC_ROTATE:
      finishWithAction(FrontlightPanelAction::RotateRight);
      return;
    default:
      return;
  }
}
