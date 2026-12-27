#include "SettingsActivity.h"

#include <BoardConfig.h>
#include <DateFormatting.h>
#include <GfxRenderer.h>
#include <HalGPIO.h>
#ifndef SIMULATOR
#include <HalDisplay.h>
#endif
#include <I18n.h>
#include <Logging.h>
#include <WiFi.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "AppCapabilities.h"
#include "BackupStatsActivity.h"
#include "BleSettingsActivity.h"
#include "ButtonRemapActivity.h"
#include "CardFilesDownloadActivity.h"
#include "ClearCacheActivity.h"
#include "ClockOffsetActivity.h"
#include "ClockSyncActivity.h"
#include "LanguageDownloadActivity.h"
#include "CrossPointSettings.h"
#include "DeviceCapabilities.h"
#include "FontSelectionActivity.h"
#if CROSSINK_SCALABLE_FONTS
#include "TtfRenderOptionsActivity.h"
#endif
#include "DictionariesActivity.h"
#include "FrontlightTimePickerActivity.h"
#include "KOReaderSettingsActivity.h"
#include "KeyboardLayoutsActivity.h"
#include "MappedInputManager.h"
#include "OpdsServerListActivity.h"
#include "QuickActions.h"
#include "QuickActionsActivity.h"
#include "SdCardFontSystem.h"
#include "SdFirmwareUpdateActivity.h"
#include "SettingsList.h"
#include "SilentRestart.h"
#include "StatusBarSettingsActivity.h"
#include "activities/network/WifiSelectionActivity.h"
#include "activities/reader/GlobalReadingStats.h"
#include "activities/util/ConfirmationActivity.h"
#include "activities/util/IntervalSelectionActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "activities/util/OptionSelectionActivity.h"
#include "activities/apps/ClockFace.h"
#include "components/CompactHeader.h"
#include "components/HeaderDate.h"
#include "components/CodenameMark.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "components/UIThemeTokens.h"
#include "components/UiAppHelpers.h"
#include "components/icons/frontlightHeaderIcons.h"
#include "components/icons/listIcons.h"
#include "components/icons/readingStatsIcons.h"
#include "components/icons/settingsIcons.h"
#include "fontIds.h"
#include "util/DictionaryRegistry.h"
#include "util/FrontlightSchedule.h"
#include "util/LanguagePacks.h"
#include "util/WordListExport.h"

namespace fui = freeink::ui;

namespace {
constexpr fui::ActionId ACTION_ROW = 1;
constexpr fui::ActionId ACTION_GROUP = 2;

// Settings root: one row per group, sorted by what you want to do. The row index is
// also selectedCategoryIndex once the group is open.
enum SettingsGroup : int {
  GroupReading,
  GroupScreen,
  GroupSleep,
  GroupDateTime,
  GroupButtons,
  GroupLanguage,
  GroupLibrary,
  GroupNetwork,
  GroupDevice,
  GroupCount
};
struct SettingsGroupInfo {
  StrId name;
  StrId description;
  const freeink::Icon* icon;
};
const SettingsGroupInfo SETTINGS_GROUPS[GroupCount] = {
    {StrId::STR_GRP_READING, StrId::STR_GRP_READING_DESC, &icon_book_open_32},
    {StrId::STR_GRP_SCREEN, StrId::STR_GRP_SCREEN_DESC, &icon_image_32},
    {StrId::STR_GRP_SLEEP, StrId::STR_GRP_SLEEP_DESC, &icon_settings_sleep_32},
    {StrId::STR_GRP_DATETIME, StrId::STR_GRP_DATETIME_DESC, &icon_settings_calendar_32},
    {StrId::STR_GRP_BUTTONS, StrId::STR_GRP_BUTTONS_DESC, &icon_sliders_horizontal_32},
    {StrId::STR_GRP_LANGUAGE, StrId::STR_GRP_LANGUAGE_DESC, &icon_case_sensitive_32},
    {StrId::STR_LIBRARY, StrId::STR_GRP_LIBRARY_DESC, &icon_lyra_library_32},
    {StrId::STR_GRP_NETWORK, StrId::STR_GRP_NETWORK_DESC, &icon_wifi_32},
    {StrId::STR_GRP_DEVICE, StrId::STR_GRP_DEVICE_DESC, &icon_cog_32},
};
}  // namespace

namespace {
constexpr int systemVersionFooterBottomInset = 15;
// Faster Screen Link confirmation window: unconfirmed, it switches back.
constexpr uint32_t FAST_SCREEN_LINK_CONFIRM_MS = 10000;
constexpr size_t controlsParentBaseCount = 4;
constexpr size_t controlsHomeButtonCount = 4;
constexpr size_t controlsPowerMinCount = 2;
constexpr size_t controlsPowerMaxCount = 3;
constexpr size_t controlsFrontButtonCount = 5;  // the rows buildControlsFrontButtonSettingsList adds
constexpr size_t controlsSideButtonBaseCount = 6;  // orientation-aware row removed (rotation is built in)

void formatFrontlightScheduleTime(const uint16_t timeOfDay, char* const buf, const size_t len) {
  const FrontlightSchedule::TimeOfDay time = FrontlightSchedule::timeOfDayFromMinutes(timeOfDay);
  snprintf(buf, len, "%u:%02u %s", static_cast<unsigned>(time.hour12), static_cast<unsigned>(time.minute),
           I18N.get(time.isPm ? StrId::STR_PM : StrId::STR_AM));
}

Rect settingsHeaderRect(const ThemeMetrics& metrics, const int pageWidth) {
  return Rect{0, metrics.topPadding, pageWidth, CompactHeader::headerBottomY(metrics) - metrics.topPadding};
}

uint8_t enumDisplayIndexForRawValue(const SettingInfo& setting, uint8_t rawValue) {
  if (setting.enumRawValues.empty()) {
    return rawValue;
  }

  auto it = std::find(setting.enumRawValues.begin(), setting.enumRawValues.end(), rawValue);
  if (it == setting.enumRawValues.end()) {
    return 0;
  }
  return static_cast<uint8_t>(std::distance(setting.enumRawValues.begin(), it));
}

uint8_t enumRawValueForDisplayIndex(const SettingInfo& setting, uint8_t displayIndex) {
  if (setting.enumRawValues.empty()) {
    return displayIndex;
  }
  if (displayIndex >= setting.enumRawValues.size()) {
    return setting.enumRawValues.front();
  }
  return setting.enumRawValues[displayIndex];
}

std::string formatUtcOffset(uint8_t biasedQ) {
  if (biasedQ > 104) biasedQ = 48;
  const int totalMinutes = (static_cast<int>(biasedQ) - 48) * 15;
  const bool neg = totalMinutes < 0;
  const int absMinutes = neg ? -totalMinutes : totalMinutes;
  char buf[16];
  snprintf(buf, sizeof(buf), "UTC%c%d:%02d", neg ? '-' : '+', absMinutes / 60, absMinutes % 60);
  return buf;
}

std::string formatCompactDuration(const uint32_t seconds) {
  char buf[24];
  if (seconds < 60) {
    snprintf(buf, sizeof(buf), "%lus", static_cast<unsigned long>(seconds));
  } else if (seconds % 60 == 0) {
    snprintf(buf, sizeof(buf), "%lum", static_cast<unsigned long>(seconds / 60));
  } else {
    snprintf(buf, sizeof(buf), "%lum %lus", static_cast<unsigned long>(seconds / 60),
             static_cast<unsigned long>(seconds % 60));
  }
  return buf;
}

void drawSystemVersionFooter(const GfxRenderer& renderer, const int pageWidth, const int pageHeight,
                             const ThemeMetrics& metrics) {
  // "VARAGH 1.3.0 Lion" and the codename mark; Check for Updates shows the full
  // version string.
  const std::string label = std::string(tr(STR_CROSSINK)) + " " + CodenameMark::versionLabel();
  const int bottomLineY =
      pageHeight - metrics.buttonHintsHeight - metrics.verticalSpacing - systemVersionFooterBottomInset;
  CodenameMark::drawLabelCentered(renderer, SMALL_FONT_ID, pageWidth, bottomLineY, label.c_str());
}

bool isNightTimeSetting(const SettingInfo& setting) {
  return setting.value16Ptr == &CrossPointSettings::frontlightNightStart ||
         setting.value16Ptr == &CrossPointSettings::frontlightNightEnd;
}

// Settings picked with the clock-style time picker.
bool isLightTimeSetting(const SettingInfo& setting) {
  return setting.value16Ptr == &CrossPointSettings::frontlightScheduleStart ||
         setting.value16Ptr == &CrossPointSettings::frontlightScheduleEnd || isNightTimeSetting(setting);
}

std::string formatSettingValue(const SettingInfo& setting) {
  if (isLightTimeSetting(setting)) {
    const uint16_t timeOfDay = SETTINGS.*(setting.value16Ptr);
    const bool enabled = isNightTimeSetting(setting)
                             ? SETTINGS.frontlightNightEnabled != 0 || SETTINGS.screenDarkAtNight != 0
                             : SETTINGS.frontlightScheduleEnabled != 0;
    if (!enabled || !FrontlightSchedule::isTimeOfDayValid(timeOfDay)) return "--";
    char valueBuffer[16];
    formatFrontlightScheduleTime(timeOfDay, valueBuffer, sizeof(valueBuffer));
    return valueBuffer;
  }
  if (setting.nameId == StrId::STR_TIME_TO_SLEEP) {
    if (SETTINGS.sleepTimeoutMinutes >= CrossPointSettings::SLEEP_TIMEOUT_NEVER_MINUTES) {
      return tr(STR_SLEEP_NEVER);
    }
    char valueBuffer[32];
    snprintf(valueBuffer, sizeof(valueBuffer), tr(STR_SLEEP_TIMER_VALUE_FORMAT),
             static_cast<unsigned int>(SETTINGS.*(setting.valuePtr)));
    return valueBuffer;
  }
  if (setting.valuePtr == &CrossPointSettings::lineHeightPercent) {
    return std::to_string(SETTINGS.*(setting.valuePtr)) + "%";
  }
  if (setting.valuePtr == &CrossPointSettings::readingIdleTimeThresholdUnits) {
    return formatCompactDuration(SETTINGS.getReadingIdleTimeThresholdSeconds());
  }
  if (setting.valuePtr == &CrossPointSettings::clockUtcOffsetQ) {
    return formatUtcOffset(SETTINGS.*(setting.valuePtr));
  }
  return std::to_string(SETTINGS.*(setting.valuePtr));
}

fui::BitmapRef swipeActionIcon(const StrId nameId) {
  switch (nameId) {
    case StrId::STR_LEFT_EDGE_UP:
    case StrId::STR_RIGHT_EDGE_UP:
      return fui::bitmapFromIcon(icon_arrow_up_24);
    case StrId::STR_LEFT_EDGE_DOWN:
    case StrId::STR_RIGHT_EDGE_DOWN:
      return fui::bitmapFromIcon(icon_arrow_down_24);
    case StrId::STR_TWO_FINGER_SWIPE_UP:
      return fui::bitmapFromIcon(icon_arrows_up_24);
    case StrId::STR_TWO_FINGER_SWIPE_DOWN:
      return fui::bitmapFromIcon(icon_arrows_down_24);
    case StrId::STR_TWO_FINGER_SWIPE_LEFT:
      return fui::bitmapFromIcon(icon_arrows_left_24);
    case StrId::STR_TWO_FINGER_SWIPE_RIGHT:
      return fui::bitmapFromIcon(icon_arrows_right_24);
    default:
      return {};
  }
}

fui::BitmapRef frontlightScheduleEndpointIcon(const SettingInfo& setting) {
  if (setting.value16Ptr == &CrossPointSettings::frontlightScheduleStart) {
    return fui::bitmapFromIcon(icon_lightbulb_28);
  }
  if (setting.value16Ptr == &CrossPointSettings::frontlightScheduleEnd) {
    return fui::bitmapFromIcon(icon_lightbulb_off_28);
  }
  return {};
}

bool isTwoFingerSwipeSetting(const uint8_t CrossPointSettings::* const valuePtr) {
  return valuePtr == &CrossPointSettings::twoFingerSwipeUp || valuePtr == &CrossPointSettings::twoFingerSwipeDown ||
         valuePtr == &CrossPointSettings::twoFingerSwipeLeft || valuePtr == &CrossPointSettings::twoFingerSwipeRight;
}

std::string trimAsciiSpaces(const std::string& value) {
  size_t start = 0;
  while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start]))) {
    start++;
  }
  size_t end = value.size();
  while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
    end--;
  }
  return value.substr(start, end - start);
}
}  // namespace

SettingsActivity::SettingsActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const bool dismissOnUpSwipe,
                                   const bool returnToParentOnClose, const View view)
    : Activity(view == View::FileBrowser ? "FileBrowserSettings" : "Settings", renderer, mappedInput),
      dismissOnUpSwipe(dismissOnUpSwipe),
      returnToParentOnClose(returnToParentOnClose),
      view(view),
      entryOrientation(renderer.getOrientation()),
      uiTarget(makeUiTarget(renderer)),
      app(uiTarget, uiTarget.deviceContext()) {}

void SettingsActivity::rebuildSettingsLists() {
  displaySettings.clear();
  displaySleepSettings.clear();
  dateTimeSettings.clear();
  displayDeskTileSettings.clear();
  readerSettings.clear();
  readerPageLayoutSettings.clear();
  languageSettings.clear();
  controlsSettings.clear();
  controlsPowerSettings.clear();
  controlsHomeButtonSettings.clear();
  controlsFrontButtonSettings.clear();
  controlsSideButtonSettings.clear();
  controlsControlCenterSettings.clear();
  controlsTapsGesturesSettings.clear();
  generalSettings.clear();
  networkSettings.clear();
  systemFilesCacheSettings.clear();
  fileBrowserSettings.clear();
  systemReadingStatsSettings.clear();

  if (isFileBrowserView()) {
    fileBrowserSettings = buildFileBrowserSettingsList(getBaseSettingsList());
    currentSettings = &fileBrowserSettings;
    settingsCount = static_cast<int>(currentSettings->size());
    return;
  }

  // Pick up any fonts uploaded/deleted over the web server since the last
  // reader activity ran — otherwise the font rows show a stale list.
  const bool needsFonts = selectedCategoryIndex == GroupReading;
  if (needsFonts) sdFontSystem.refreshIfDirty();

  dictionaryRegistry.refreshIfDirty();
  const auto allSettings = getSettingsList(needsFonts ? &sdFontSystem.registry() : nullptr, &dictionaryRegistry);
  displaySettings = buildGroupedDisplaySettingsList(allSettings);
#ifndef SIMULATOR
  if (BoardConfig::isX4Pro() || CROSSINK_APP_DEVICE_X4CLASSIC) {
    displaySettings.erase(
        std::remove_if(displaySettings.begin(), displaySettings.end(),
                       [](const SettingInfo& setting) { return setting.valuePtr == &CrossPointSettings::fadingFix; }),
        displaySettings.end());
  }
  const bool offerFastScreenLink = display.supportsFastLink();
#else
  const bool offerFastScreenLink = false;
#endif
  if (!offerFastScreenLink) {
    displaySettings.erase(std::remove_if(displaySettings.begin(), displaySettings.end(),
                                         [](const SettingInfo& setting) {
                                           return setting.valuePtr == &CrossPointSettings::fastScreenLink;
                                         }),
                          displaySettings.end());
  }
  displaySleepSettings = buildDisplaySleepSettingsList(allSettings);
  dateTimeSettings = buildDateTimeSettingsList(allSettings);
  displayDeskTileSettings = buildDisplayDeskTilesSettingsList(allSettings);
  controlsControlCenterSettings = buildControlsControlCenterSettingsList(allSettings);
  readerSettings = buildReadingSettingsList(allSettings);
#if CROSSINK_SCALABLE_FONTS
  if (needsFonts && sdFontSystem.isScalableFamily(SETTINGS.sdFontFamilyName)) {
    const auto text = std::find_if(readerSettings.begin(), readerSettings.end(),
                                   [](const SettingInfo& s) { return s.nameId == StrId::STR_SEC_TEXT; });
    const auto insertAt = text == readerSettings.end() ? readerSettings.end() : std::next(text);
    readerSettings.insert(insertAt, SettingInfo::Action(StrId::STR_TTF_RENDERING, SettingAction::TtfRendering));
  }
#endif
  readerPageLayoutSettings = buildSettingsPageLayoutList(allSettings);
  languageSettings = buildLanguageSettingsList(allSettings);
  generalSettings = buildGeneralSettingsList(allSettings);
  networkSettings = buildNetworkSettingsList();
  systemFilesCacheSettings = buildSystemFilesCacheSettingsList(allSettings);
  systemReadingStatsSettings = buildSystemReadingStatsSettingsList(allSettings);
  controlsSettings = buildControlsSettingsParentList(allSettings);
  controlsPowerSettings = buildControlsPowerSettingsList(allSettings);
  controlsHomeButtonSettings = buildControlsHomeButtonSettingsList(allSettings);
  controlsTapsGesturesSettings = buildControlsTapsGesturesSettingsList(allSettings, /*touchLock=*/true);
  const size_t expectedSideButtonCount =
      controlsSideButtonBaseCount + (hasSideButtonChordSetting(allSettings) ? 1u : 0u);
#if CROSSINK_APP_CAP_TOUCH
  if (!gpio.hasTouch()) {
    controlsFrontButtonSettings = buildControlsFrontButtonSettingsList(allSettings);
  }
  controlsSideButtonSettings = buildControlsSideButtonSettingsList(allSettings);

  const bool hasTouch = gpio.hasTouch();
  const bool hasHomeKey = gpio.hasHomeKey();
  const size_t expectedControlsCount = controlsParentBaseCount - (hasTouch ? 1u : 0u) + (hasHomeKey ? 1u : 0u) +
                                       (hasSettingByName(allSettings, StrId::STR_TILT_PAGE_TURN) ? 1u : 0u) +
                                       (hasSettingByName(allSettings, StrId::STR_TILT_PAGE_TURN_DIRECTION) ? 1u : 0u) +
                                       (hasSettingByName(allSettings, StrId::STR_NEXT_PAGE) ? 1u : 0u) +
                                       (Frontlight.present() && gpio.hasTouch() ? 1u : 0u);  // Control Center
  const size_t expectedFrontButtonCount = hasTouch ? 0u : controlsFrontButtonCount;
#else
  controlsFrontButtonSettings = buildControlsFrontButtonSettingsList(allSettings);
  controlsSideButtonSettings = buildControlsSideButtonSettingsList(allSettings);

  const size_t expectedControlsCount = controlsParentBaseCount + (gpio.hasHomeKey() ? 1u : 0u) +
                                       (hasSettingByName(allSettings, StrId::STR_TILT_PAGE_TURN) ? 1u : 0u) +
                                       (hasSettingByName(allSettings, StrId::STR_TILT_PAGE_TURN_DIRECTION) ? 1u : 0u) +
                                       (hasSettingByName(allSettings, StrId::STR_NEXT_PAGE) ? 1u : 0u) +
                                       (Frontlight.present() && gpio.hasTouch() ? 1u : 0u);  // Control Center
  constexpr size_t expectedFrontButtonCount = controlsFrontButtonCount;
#endif
  if (controlsSettings.size() != expectedControlsCount ||
      (gpio.hasHomeKey() && controlsHomeButtonSettings.size() != controlsHomeButtonCount) ||
      controlsPowerSettings.size() < controlsPowerMinCount || controlsPowerSettings.size() > controlsPowerMaxCount ||
      controlsFrontButtonSettings.size() != expectedFrontButtonCount ||
      controlsSideButtonSettings.size() != expectedSideButtonCount) {
    LOG_ERR("SET", "Unexpected controls menu counts: controls=%u/%u home=%u power=%u front=%u side=%u",
            static_cast<uint32_t>(controlsSettings.size()), static_cast<uint32_t>(expectedControlsCount),
            static_cast<uint32_t>(controlsHomeButtonSettings.size()),
            static_cast<uint32_t>(controlsPowerSettings.size()),
            static_cast<uint32_t>(controlsFrontButtonSettings.size()),
            static_cast<uint32_t>(controlsSideButtonSettings.size()));
  }

  setCurrentSettingsForCategory();
}

void SettingsActivity::setCurrentSettingsForCategory() {
  if (isFileBrowserView()) {
    currentSettings = &fileBrowserSettings;
    settingsCount = static_cast<int>(currentSettings->size());
    return;
  }

  switch (selectedCategoryIndex) {
    case GroupReading:
      currentSettings = activeSubmenu == SettingAction::ReaderPageLayout ? &readerPageLayoutSettings : &readerSettings;
      break;
    case GroupScreen:
      currentSettings =
          activeSubmenu == SettingAction::DisplayDeskTiles ? &displayDeskTileSettings : &displaySettings;
      break;
    case GroupSleep:
      currentSettings = &displaySleepSettings;
      break;
    case GroupDateTime:
      currentSettings = &dateTimeSettings;
      break;
    case GroupButtons:
      switch (activeSubmenu) {
        case SettingAction::ControlsPowerButton:
          currentSettings = &controlsPowerSettings;
          break;
        case SettingAction::ControlsHomeButton:
          currentSettings = &controlsHomeButtonSettings;
          break;
        case SettingAction::ControlsFrontButtons:
          currentSettings = &controlsFrontButtonSettings;
          break;
        case SettingAction::ControlsSideButtons:
          currentSettings = &controlsSideButtonSettings;
          break;
        case SettingAction::ControlsControlCenter:
          currentSettings = &controlsControlCenterSettings;
          break;
        case SettingAction::ControlsTapsGestures:
          currentSettings = &controlsTapsGesturesSettings;
          break;
        default:
          currentSettings = &controlsSettings;
          break;
      }
      break;
    case GroupLanguage:
      currentSettings = &languageSettings;
      break;
    case GroupLibrary:
      currentSettings =
          activeSubmenu == SettingAction::SystemGlobalStats ? &systemReadingStatsSettings : &systemFilesCacheSettings;
      break;
    case GroupNetwork:
      currentSettings = &networkSettings;
      break;
    case GroupDevice:
      currentSettings = &generalSettings;
      break;
    default:  // group list: no rows
      currentSettings = &networkSettings;
      settingsCount = 0;
      return;
  }
  settingsCount = static_cast<int>(currentSettings->size());
}

void SettingsActivity::enterCategory(int categoryIndex) {
  selectedCategoryIndex = categoryIndex;
  activeSubmenu = SettingAction::None;
  parentSubmenu = SettingAction::None;
  setCurrentSettingsForCategory();
  showSettingSelection = true;
}

StrId SettingsActivity::activeSubmenuTitleId() const {
  switch (activeSubmenu) {
    case SettingAction::DisplayDeskTiles:
      return StrId::STR_DESK_TILES;
    case SettingAction::ReaderPageLayout:
      return StrId::STR_READER_PAGE_LAYOUT;
    case SettingAction::ControlsPowerButton:
      return StrId::STR_POWER_BUTTON;
    case SettingAction::ControlsHomeButton:
      return StrId::STR_HOME_BUTTON;
    case SettingAction::ControlsFrontButtons:
      return StrId::STR_FRONT_BUTTONS;
    case SettingAction::ControlsSideButtons:
      return StrId::STR_SIDE_BUTTONS;
    case SettingAction::ControlsControlCenter:
      return StrId::STR_CC_CONTROL_CENTER;
    case SettingAction::ControlsTapsGestures:
      return StrId::STR_TAPS_AND_GESTURES;
    case SettingAction::SystemGlobalStats:
      return StrId::STR_READING_STATS;
    default:
      return StrId::STR_NONE_OPT;
  }
}

void SettingsActivity::openSubmenu(SettingAction action) {
  parentSubmenu = activeSubmenu;
  activeSubmenu = action;
  setCurrentSettingsForCategory();
  selectedSettingIndex = 1;
  showSettingSelection = true;
  while (selectedSettingIndex > 0 && selectedSettingIndex <= settingsCount &&
         (*currentSettings)[selectedSettingIndex - 1].type == SettingType::SECTION_HEADER) {
    selectedSettingIndex = ButtonNavigator::nextIndex(selectedSettingIndex, settingsCount + 1);
  }
  topIndex = 0;
}

void SettingsActivity::closeSubmenu() {
  activeSubmenu = parentSubmenu;
  parentSubmenu = SettingAction::None;
  setCurrentSettingsForCategory();
  selectedSettingIndex = 1;
  showSettingSelection = true;
}

bool SettingsActivity::currentSettingUsesOptionMenu(const SettingInfo& setting) const {
  return setting.nameId != StrId::STR_FONT_FAMILY && setting.type == SettingType::ENUM &&
         settingEnumOptionCount(setting) > 1 &&
         (setting.valuePtr != nullptr || (setting.valueGetter && setting.valueSetter));
}

void SettingsActivity::openEnumOptionPicker(const SettingInfo& setting) {
  const size_t optionCount = settingEnumOptionCount(setting);
  if (optionCount == 0) return;

  std::vector<std::string> options;
  options.reserve(optionCount);
  for (uint8_t i = 0; i < optionCount; i++) {
    options.push_back(sideButtonOptionLabel(setting, i));
  }

  uint8_t currentIndex = 0;
  if (setting.valuePtr != nullptr) {
    currentIndex = enumDisplayIndexForRawValue(setting, SETTINGS.*(setting.valuePtr));
  } else if (setting.valueGetter) {
    currentIndex = setting.valueGetter();
  }
  if (currentIndex >= optionCount) currentIndex = 0;

  const SettingInfo selectedSetting = setting;
  const auto note = setting.valuePtr == &CrossPointSettings::sideButtonChordAction && mappedInput.hasTouchHardware()
                        ? OptionPopup::Note{tr(STR_NOTE), tr(STR_TOUCHSCREEN_ESCAPE_HATCH_NOTE)}
                        : OptionPopup::Note{};
  optionPopup.show(
      setting.nameId, options, currentIndex,
      [this, selectedSetting](int selectedIndex) {
        if (selectedSetting.valuePtr != nullptr) {
          SETTINGS.*(selectedSetting.valuePtr) =
              enumRawValueForDisplayIndex(selectedSetting, static_cast<uint8_t>(selectedIndex));
          if (isTwoFingerSwipeSetting(selectedSetting.valuePtr)) {
            CrossPointSettings::normalizeTwoFingerSwipeActions(SETTINGS, selectedSetting.valuePtr);
          }
          QuickActions::settingChanged(SETTINGS, selectedSetting.valuePtr);
        } else if (selectedSetting.valueSetter) {
          selectedSetting.valueSetter(static_cast<uint8_t>(selectedIndex));
        }

        const bool sleepScreenChanged = selectedSetting.valuePtr == &CrossPointSettings::sleepScreen;
        const bool quickResumeTimeoutChanged = selectedSetting.valuePtr == &CrossPointSettings::quickResumeSleepScreen;
        syncQuickResumeTimeoutForSleepScreen(sleepScreenChanged, quickResumeTimeoutChanged);
        SETTINGS.saveToFile();
        applyUiSettingChange(selectedSetting.valuePtr);
        rebuildSettingsLists();
        requestUpdate();
      },
      note);
  requestUpdate();
}

// A plain number (letter spacing) is picked from the same sheet as every other value.
void SettingsActivity::openValueOptionPicker(const SettingInfo& setting) {
  const auto range = setting.valueRange;
  const auto valuePtr = setting.valuePtr;
  if (valuePtr == nullptr || range.step == 0) return;
  std::vector<std::string> options;
  for (int value = range.min; value <= range.max; value += range.step) options.push_back(std::to_string(value));
  optionPopup.show(setting.nameId, options, (SETTINGS.*valuePtr - range.min) / range.step,
                   [this, valuePtr, range](const int selected) {
                     SETTINGS.*valuePtr = static_cast<uint8_t>(range.min + selected * range.step);
                     SETTINGS.saveToFile();
                     rebuildSettingsLists();
                     requestUpdate();
                   });
  requestUpdate();
}

void SettingsActivity::openScreenMarginPicker(const SettingInfo& setting) {
  if (setting.valuePtr == nullptr) return;

  const SettingInfo selectedSetting = setting;
  startActivityForResult(
      std::make_unique<IntervalSelectionActivity>(
          renderer, mappedInput, "ScreenMarginInterval", selectedSetting.nameId, SETTINGS.*(selectedSetting.valuePtr),
          CrossPointSettings::MIN_SCREEN_MARGIN, CrossPointSettings::MAX_SCREEN_MARGIN,
          CrossPointSettings::SCREEN_MARGIN_SMALL_STEP, CrossPointSettings::SCREEN_MARGIN_LARGE_STEP,
          StrId::STR_NONE_OPT, /*readerActivity=*/false,
          /*allowPowerAsConfirm=*/false, /*ignoreInitialConfirmRelease=*/false, /*showPercentValue=*/false,
          StrId::STR_NONE_OPT, /*overrideDisabledReaderTouchscreen=*/false, /*showTouchHeaderBackButton=*/true,
          /*valueFormatter=*/nullptr, /*tapStep=*/5, /*useReaderSlider=*/true,
          selectedSetting.valuePtr == &CrossPointSettings::screenMarginVertical
              ? IntervalSelectionActivity::ReaderPreviewSetting::VerticalMargin
              : IntervalSelectionActivity::ReaderPreviewSetting::HorizontalMargin),
      [this, selectedSetting](const ActivityResult& result) {
        if (!result.isCancelled) {
          SETTINGS.*(selectedSetting.valuePtr) = static_cast<uint8_t>(std::clamp(
              std::get<IntervalResult>(result.data).value, static_cast<uint32_t>(CrossPointSettings::MIN_SCREEN_MARGIN),
              static_cast<uint32_t>(CrossPointSettings::MAX_SCREEN_MARGIN)));
          SETTINGS.saveToFile();
        }
        requestUpdate();
      });
}

void SettingsActivity::openWordSpacingPicker() {
  startActivityForResult(
      std::make_unique<IntervalSelectionActivity>(
          renderer, mappedInput, "WordSpacingInterval", StrId::STR_WORD_SPACING, SETTINGS.wordSpacing, 0,
          CrossPointSettings::MAX_WORD_SPACING, 1, 1, StrId::STR_NONE_OPT,
          /*readerActivity=*/false, /*allowPowerAsConfirm=*/false, /*ignoreInitialConfirmRelease=*/false,
          /*showPercentValue=*/false, StrId::STR_NONE_OPT, /*overrideDisabledReaderTouchscreen=*/false,
          /*showTouchHeaderBackButton=*/true, /*valueFormatter=*/nullptr, /*tapStep=*/1,
          /*useReaderSlider=*/true, IntervalSelectionActivity::ReaderPreviewSetting::WordSpacing),
      [this](const ActivityResult& result) {
        if (!result.isCancelled) {
          SETTINGS.wordSpacing =
              static_cast<uint8_t>(std::clamp(std::get<IntervalResult>(result.data).value, static_cast<uint32_t>(0),
                                              static_cast<uint32_t>(CrossPointSettings::MAX_WORD_SPACING)));
          SETTINGS.saveToFile();
        }
        requestUpdate();
      });
}

void SettingsActivity::openLanguagePicker() {
  // VARAGH: every language; one left out of this firmware is marked for
  // download until its pack is on the SD card (util/LanguagePacks).
  std::vector<std::string> options;
  options.reserve(std::size(ALL_SORTED_LANGUAGE_INDICES));
  for (const uint8_t langIndex : ALL_SORTED_LANGUAGE_INDICES) {
    const auto lang = static_cast<Language>(langIndex);
    std::string name = I18N.getLanguageName(lang);
    if (!I18n::isBuiltin(lang) && !LanguagePacks::installed(lang)) {
      name += " (";
      name += tr(STR_LANGUAGE_PACK_TAG);
      name += ")";
    }
    options.push_back(std::move(name));
  }

  const auto currentLang = static_cast<uint8_t>(I18N.getLanguage());
  const auto* begin = std::begin(ALL_SORTED_LANGUAGE_INDICES);
  const auto* end = std::end(ALL_SORTED_LANGUAGE_INDICES);
  const auto* it = std::find(begin, end, currentLang);
  int currentIndex = (it != end) ? static_cast<int>(std::distance(begin, it)) : 0;

  optionPopup.show(StrId::STR_LANGUAGE, options, currentIndex, [this](int selectedIndex) {
    if (selectedIndex < 0 || selectedIndex >= static_cast<int>(std::size(ALL_SORTED_LANGUAGE_INDICES))) {
      requestUpdate();
      return;
    }
    const uint8_t langIndex = ALL_SORTED_LANGUAGE_INDICES[selectedIndex];
    const auto lang = static_cast<Language>(langIndex);
    if (!I18n::isBuiltin(lang) && !LanguagePacks::installed(lang)) {
#if !FREEINK_MCU_S3
      // Wi-Fi next to Settings leaves the X3/X4 ~8 KB: not enough for the download.
      silentRestartToNetwork(NetworkBootTarget::LANGUAGE_PACK, langIndex);
      return;
#endif
      startActivityForResult(std::make_unique<LanguageDownloadActivity>(renderer, mappedInput, lang),
                             [this, langIndex](const ActivityResult&) {
                               if (LanguagePacks::installed(static_cast<Language>(langIndex))) applyLanguage(langIndex);
                               requestUpdate();
                             });
      return;
    }
    applyLanguage(langIndex);
    requestUpdate();
  });
  requestUpdate();
}

void SettingsActivity::applyLanguage(const uint8_t langIndex) {
  bool applied;
  {
    RenderLock lock(*this);
    applied = LanguagePacks::apply(langIndex);
  }
  // A pack that does not fit this firmware leaves the menus in English.
  SETTINGS.language = applied ? langIndex : static_cast<uint8_t>(Language::EN);
  SETTINGS.saveToFile();
}

void SettingsActivity::openStringEditor(const SettingInfo& setting) {
  std::string initialText;
  if (setting.stringGetter) {
    initialText = setting.stringGetter();
  } else if (setting.stringMaxLen > 0) {
    initialText = reinterpret_cast<const char*>(&SETTINGS) + setting.stringOffset;
  }
  if (setting.nameId == StrId::STR_DEVICE_NAME && initialText.empty()) {
    initialText = SETTINGS.getEffectiveDeviceName();
  }

  const size_t maxLength = setting.stringMaxLen > 0 ? setting.stringMaxLen - 1 : 0;
  const size_t minLength = setting.nameId == StrId::STR_DEVICE_NAME ? CrossPointSettings::MIN_DEVICE_NAME_LENGTH : 0;
  const SettingInfo selectedSetting = setting;
  startActivityForResult(std::make_unique<KeyboardEntryActivity>(renderer, mappedInput, I18N.get(setting.nameId),
                                                                 initialText, maxLength, InputType::Text, minLength),
                         [this, selectedSetting](const ActivityResult& result) {
                           if (result.isCancelled) {
                             requestUpdate();
                             return;
                           }

                           const auto* kb = std::get_if<KeyboardResult>(&result.data);
                           if (kb == nullptr) {
                             requestUpdate();
                             return;
                           }

                           const std::string value = trimAsciiSpaces(kb->text);
                           if (selectedSetting.nameId == StrId::STR_DEVICE_NAME &&
                               (value.length() < CrossPointSettings::MIN_DEVICE_NAME_LENGTH ||
                                value.length() > CrossPointSettings::MAX_DEVICE_NAME_LENGTH)) {
                             requestUpdate();
                             return;
                           }

                           if (selectedSetting.stringSetter) {
                             selectedSetting.stringSetter(value);
                           } else if (selectedSetting.stringMaxLen > 0) {
                             char* ptr = reinterpret_cast<char*>(&SETTINGS) + selectedSetting.stringOffset;
                             strncpy(ptr, value.c_str(), selectedSetting.stringMaxLen - 1);
                             ptr[selectedSetting.stringMaxLen - 1] = '\0';
                           }
                           SETTINGS.saveToFile();
                           requestUpdate();
                         });
}

void SettingsActivity::onEnter() {
  Activity::onEnter();

  // Reapply the orientation captured before the activity being replaced (for
  // example, a landscape reader) performs its normal portrait reset.
  renderer.setOrientation(entryOrientation);
  app.setDevice(uiTarget.deviceContext());

  if (!isFileBrowserView()) {
    // Dictionary names and paths are needed only while the full settings tree
    // is open. Keep the catalog out of the lightweight File Browser editor.
    dictionaryRegistry.discover();
  }

  selectedCategoryIndex = -1;
  groupListIndex = 0;
  selectedSettingIndex = isFileBrowserView() ? 0 : 1;
  activeSubmenu = SettingAction::None;
  parentSubmenu = SettingAction::None;
  if (!isFileBrowserView()) {
    preserveQuickResumeTimeoutOn =
        SETTINGS.quickResumeSleepScreen == CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_AFTER_TIMEOUT;
    quickResumeTimeoutAutoEnabled = false;
    syncQuickResumeTimeoutForSleepScreen(/*sleepScreenChanged=*/true, /*quickResumeTimeoutChanged=*/false);
  }

  rebuildSettingsLists();

  uiReady = false;
  visibleRows = 1;
  topIndex = 0;
  applySharedUiTheme(app, uiTarget);
  app.on(ACTION_ROW, &SettingsActivity::onRowEvent, this);
  app.on(ACTION_GROUP, &SettingsActivity::onGroupEvent, this);
  app.setScreen(&SettingsActivity::settingsScreen, this);

  // Trigger first update
  requestUpdate();
}

void SettingsActivity::onGroupEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<SettingsActivity*>(user);
  if (self->optionPopup.isActive() || !self->inGroupList()) return;
  if (event.value < 0 || event.value >= GroupCount) return;
  // The group's page replaces this list; a lingering flash would gray it.
  self->app.clearTapFlash();
  self->openGroup(event.value);
}

void SettingsActivity::openGroup(const int group) {
  groupListIndex = group;
  enterCategory(group);
  if (group == GroupReading) {
    // The font rows need the fonts on the card.
    RenderLock lock;
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP), true);
    rebuildSettingsLists();
  }
  topIndex = 0;
  selectedSettingIndex = 1;
  while (selectedSettingIndex < settingsCount &&
         (*currentSettings)[selectedSettingIndex - 1].type == SettingType::SECTION_HEADER) {
    ++selectedSettingIndex;
  }
  requestUpdate();
}

void SettingsActivity::onRowEvent(const fui::ActionEvent& event, void* user) {
  auto* self = static_cast<SettingsActivity*>(user);
  if (self->optionPopup.isActive()) return;
  if (event.value < 0 || event.value >= static_cast<int16_t>(self->settingsCount)) return;
  if ((*self->currentSettings)[event.value].type == SettingType::SECTION_HEADER) return;
  self->selectedSettingIndex = event.value + 1;
  if (self->isFileBrowserView()) self->showSettingSelection = false;
  // Most rows repaint a different surface (popup, sub-activity, new value);
  // a lingering tap flash would gray an unrelated element.
  self->app.clearTapFlash();
  self->toggleCurrentSetting();
}

void SettingsActivity::onExit() {
#ifndef SIMULATOR
  // A Faster Screen Link check that is still open when Settings closes (the
  // Home key, or anything else that replaces the activity stack) never hands
  // back its result, so its auto-undo would not run. Keep only a confirmed
  // faster link. The caller may hold the render lock; setFastLink() takes
  // only the SPI bus lock, which keeps the switch between frames.
  const bool confirmedFastLink = SETTINGS.fastScreenLink != 0;
  if (display.fastLinkEnabled() != confirmedFastLink) display.setFastLink(confirmedFastLink);
#endif
  if (!isFileBrowserView()) {
    dictionaryRegistry.clear();
    sdFontSystem.releaseRegistry();
  }
  // Child Settings returns to the reader's panel; ordinary Settings still
  // returns Home in its usual portrait orientation.
  renderer.setOrientation(returnToParentOnClose ? entryOrientation : GfxRenderer::Orientation::Portrait);
  Activity::onExit();

  UITheme::getInstance().reload();  // Re-apply theme in case it was changed
}

void SettingsActivity::closeRootSettings() {
  SETTINGS.saveToFile();
  if (returnToParentOnClose) {
    finishToParent();
  } else {
    onGoHome();
  }
}

void SettingsActivity::finishToParent() {
  setResult(TtfRenderOptionsResult{ttfRenderingChanged});
  finish();
}

void SettingsActivity::applyUiSettingChange(uint8_t CrossPointSettings::* valuePtr) {
  // Theme and UI-scale changes take effect immediately, on this screen —
  // reload the theme and re-derive the app's fonts and tokens so the very
  // next repaint is in the new look.
  const bool themeChanged = valuePtr == &CrossPointSettings::uiTheme;
  const bool scaleChanged = valuePtr == &CrossPointSettings::uiScale;
  if (!themeChanged && !scaleChanged) {
    return;
  }

  // Rendering reads the shared theme tokens field-by-field. Hold the same
  // mutex used by the render task while replacing the theme and fonts, then
  // release it before requestUpdate() triggers the next repaint.
  {
    RenderLock lock(*this);
    if (themeChanged) {
      UITheme::getInstance().reload();
    }
    const auto spec = uiScaleSpec();
    uiTarget.setFont(fui::GfxRendererTarget::FONT_SMALL, spec.smallFontId);
    uiTarget.setFont(fui::GfxRendererTarget::FONT_BODY, spec.bodyFontId);
    uiTarget.setFont(fui::GfxRendererTarget::FONT_TITLE, spec.titleFontId);
    applySharedUiTheme(app, uiTarget);
  }
}

void SettingsActivity::loop() {
  if (optionPopup.handleInput(mappedInput, [this] { requestUpdate(); })) return;

  const auto& metrics = UITheme::getInstance().getMetrics();
  if (TouchHeaderBackButton::wasTapped(mappedInput, settingsHeaderRect(metrics, renderer.getScreenWidth()))) {
    goBack();
    return;
  }

  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    showSettingSelection = true;
    if (inGroupList()) {
      openGroup(groupListIndex);
    } else {
      toggleCurrentSetting();
      requestUpdate();
    }
    return;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    goBack();
    return;
  }

  // Touch goes through the FreeInkApp: render() registered the group or row
  // hit rects; route the snapshot and let the handlers dispatch.
  if (uiReady) {
    const fui::InputSnapshot snap = touchSnapshotFrom(mappedInput);
    if (snap.touchPressed || snap.touchReleased) {
      const auto event = app.route(snap);
      // No pressed-state repaint here: it would cost a second e-ink refresh
      // per tap and paint a transient double pill on tab switches whose
      // erased black leaves a partial-refresh ghost.
      if (app.invalidated()) requestUpdate();
      if (event) return;  // dispatched to onGroupEvent/onRowEvent
    }
  }

  // Swipes scroll the viewport; the selection stays put (it may scroll
  // off-screen) and button navigation pulls the view back to it.
  const auto swipe = mappedInput.wasSwipe();
#if CROSSINK_APP_CAP_TOUCH
  // Settings opened from the frontlight panel keeps its quick exit, but only
  // from the lower-edge gesture band. Ordinary upward swipes scroll the list
  // in both portrait and landscape.
  const bool dismissFromBottomEdge =
      dismissOnUpSwipe && swipe == MappedInputManager::SwipeDir::Up && mappedInput.wasBottomEdgeUpSwipe();
  if (dismissFromBottomEdge) {
#else
  if (dismissOnUpSwipe && swipe == MappedInputManager::SwipeDir::Up) {
#endif
    SETTINGS.saveToFile();
    finishToParent();
    return;
  }
  if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down) {
    const int delta = swipe == MappedInputManager::SwipeDir::Up ? visibleRows : -visibleRows;
    const int next = scrollListBy(topIndex, delta, visibleRows, inGroupList() ? GroupCount : settingsCount);
    if (next != topIndex) {
      topIndex = next;
      requestUpdate();
    }
    return;
  }

  // Buttons walk the group list, or the open group's rows (1..settingsCount).
  const auto navigateRows = [this](const bool forward) {
    if (inGroupList()) {
      groupListIndex = forward ? ButtonNavigator::nextIndex(groupListIndex, GroupCount)
                               : ButtonNavigator::previousIndex(groupListIndex, GroupCount);
      topIndex = followListSelection(groupListIndex, topIndex, visibleRows, GroupCount);
      requestUpdate();
      return;
    }
    if (settingsCount <= 0) return;
    int index = selectedSettingIndex;
    for (int tries = 0; tries < settingsCount; ++tries) {  // skip section headers
      index = forward ? (index >= settingsCount ? 1 : index + 1) : (index <= 1 ? settingsCount : index - 1);
      if ((*currentSettings)[index - 1].type != SettingType::SECTION_HEADER) break;
    }
    selectedSettingIndex = index;
    showSettingSelection = true;
    topIndex = followListSelection(selectedSettingIndex - 1, topIndex, visibleRows, settingsCount);
    requestUpdate();
  };
  // Up/Down and Left/Right all walk the list (the X4 Pro's side keys arrive as Left/Right in menus).
  const auto previousButtons = ButtonNavigator::getPreviousButtons();
  const auto nextButtons = ButtonNavigator::getNextButtons();
  buttonNavigator.onRelease(nextButtons, [&] { navigateRows(true); });
  buttonNavigator.onRelease(previousButtons, [&] { navigateRows(false); });
  if (!isFileBrowserView()) {
    buttonNavigator.onContinuous(nextButtons, [&] { navigateRows(true); });
    buttonNavigator.onContinuous(previousButtons, [&] { navigateRows(false); });
  }
}

// Back: leave a submenu, then the group, then Settings.
void SettingsActivity::goBack() {
  if (isFileBrowserView() || inGroupList()) {
    closeRootSettings();
  } else if (activeSubmenu != SettingAction::None) {
    closeSubmenu();
    requestUpdate();
  } else {
    selectedCategoryIndex = -1;
    activeSubmenu = parentSubmenu = SettingAction::None;
    setCurrentSettingsForCategory();
    topIndex = followListSelection(groupListIndex, 0, visibleRows, GroupCount);
    requestUpdate();
  }
}

// Switching on asks first: it trades battery for faster online lookups.
void SettingsActivity::toggleOnlineWifi() {
  if (SETTINGS.onlineDictWifiAlwaysOn != 0) {
    SETTINGS.onlineDictWifiAlwaysOn = 0;
    SETTINGS.saveToFile();
    requestUpdate();
    return;
  }
  startActivityForResult(std::make_unique<ConfirmationActivity>(renderer, mappedInput, tr(STR_ONLINE_WIFI_ALWAYS),
                                                                tr(STR_ONLINE_WIFI_WARNING)),
                         [this](const ActivityResult& result) {
                           if (!result.isCancelled) {
                             SETTINGS.onlineDictWifiAlwaysOn = 1;
                             SETTINGS.saveToFile();
                           }
                           requestUpdate();
                         });
}

void SettingsActivity::toggleFastScreenLink() {
#ifndef SIMULATOR
  if (SETTINGS.fastScreenLink != 0) {
    {
      RenderLock lock(*this);
      display.setFastLink(false);
    }
    SETTINGS.fastScreenLink = 0;
    SETTINGS.saveToFile();
    requestUpdate();
    return;
  }

  {
    RenderLock lock(*this);
    display.setFastLink(true);
  }
  // The question is drawn over the faster link itself. If the panel cannot
  // follow it the dialog is unreadable, nobody confirms, and the timeout below
  // switches back to the normal clock.
  startActivityForResult(
      std::make_unique<ConfirmationActivity>(renderer, mappedInput, tr(STR_FAST_SCREEN_LINK),
                                             tr(STR_FAST_SCREEN_LINK_CONFIRM), /*ignoreInitialConfirmRelease=*/false,
                                             /*overrideDisabledReaderTouchscreen=*/false, FAST_SCREEN_LINK_CONFIRM_MS),
      [this](const ActivityResult& result) {
        const bool keep = !result.isCancelled;
        if (!keep) {
          RenderLock lock(*this);
          display.setFastLink(false);
        }
        SETTINGS.fastScreenLink = keep ? 1 : 0;
        SETTINGS.saveToFile();
        requestUpdate();
      });
#endif
}

bool SettingsActivity::handleHomeGesture() {
  if (optionPopup.isActive()) {
    optionPopup.dismiss(mappedInput, [this] { requestUpdate(); });
  } else {
    goBack();
  }
  return true;
}

void SettingsActivity::saveWordList() {
  constexpr unsigned long MESSAGE_MS = 2500;
  {
    RenderLock lock(*this);
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
    const int words = WordListExport::writeCsv();
    char message[96];
    snprintf(message, sizeof(message), words < 0 ? tr(STR_WORD_LIST_FAILED) : tr(STR_WORD_LIST_SAVED), words);
    renderer.clearScreen();
    GUI.drawPopup(renderer, message);
  }
  delay(MESSAGE_MS);
  requestUpdate();
}

void SettingsActivity::toggleCurrentSetting() {
  int selectedSetting = selectedSettingIndex - 1;
  if (selectedSetting < 0 || selectedSetting >= settingsCount) {
    return;
  }

  const auto& setting = (*currentSettings)[selectedSetting];
  const bool sleepScreenChanged = setting.valuePtr == &CrossPointSettings::sleepScreen;
  const bool quickResumeTimeoutChanged = setting.valuePtr == &CrossPointSettings::quickResumeSleepScreen;

  if (setting.nameId == StrId::STR_TIME_TO_SLEEP) {
    openSleepTimeoutPicker();
    return;
  }
  if (isLightTimeSetting(setting)) {
    openFrontlightScheduleTimePicker(setting.value16Ptr, setting.nameId);
    return;
  }
  if (setting.valuePtr == &CrossPointSettings::lineHeightPercent) {
    openLineHeightPicker();
    return;
  }
  if (setting.valuePtr == &CrossPointSettings::wordSpacing) {
    openWordSpacingPicker();
    return;
  }
  if (setting.valuePtr == &CrossPointSettings::screenMarginVertical ||
      setting.valuePtr == &CrossPointSettings::screenMarginHorizontal) {
    openScreenMarginPicker(setting);
    return;
  }
  if (setting.valuePtr == &CrossPointSettings::readingIdleTimeThresholdUnits) {
    openIdleTimeThresholdPicker();
    return;
  }
  if (setting.valuePtr == &CrossPointSettings::clockUtcOffsetQ) {
    startActivityForResult(std::make_unique<ClockOffsetActivity>(renderer, mappedInput), [this](const ActivityResult&) {
      SETTINGS.saveToFile();
      requestUpdate();
    });
    return;
  }
  if (setting.type == SettingType::STRING) {
    openStringEditor(setting);
    return;
  }
  if (setting.valuePtr == &CrossPointSettings::fastScreenLink) {
    toggleFastScreenLink();
    return;
  }
  if (setting.valuePtr == &CrossPointSettings::onlineDictWifiAlwaysOn) {
    toggleOnlineWifi();
    return;
  }
  if (setting.nameId == StrId::STR_FONT_FAMILY && setting.type == SettingType::ENUM) {
    startActivityForResult(std::make_unique<FontSelectionActivity>(renderer, mappedInput, &sdFontSystem.registry()),
                           [this](const ActivityResult&) {
                             SETTINGS.saveToFile();
                             rebuildSettingsLists();
                           });
    return;
  }

  if (currentSettingUsesOptionMenu(setting)) {
    openEnumOptionPicker(setting);
    return;
  }

  if (setting.type == SettingType::TOGGLE && setting.valuePtr != nullptr) {
    // Toggle the boolean value using the member pointer
    const bool currentValue = SETTINGS.*(setting.valuePtr);
    SETTINGS.*(setting.valuePtr) = !currentValue;
  } else if (setting.type == SettingType::ENUM && setting.valuePtr != nullptr) {
    const uint8_t currentValue = SETTINGS.*(setting.valuePtr);
    const uint8_t currentIndex = enumDisplayIndexForRawValue(setting, currentValue);
    const size_t optionCount = settingEnumOptionCount(setting);
    if (optionCount == 0) return;
    const uint8_t nextIndex = (currentIndex + 1) % static_cast<uint8_t>(optionCount);
    SETTINGS.*(setting.valuePtr) = enumRawValueForDisplayIndex(setting, nextIndex);
    QuickActions::settingChanged(SETTINGS, setting.valuePtr);
  } else if (setting.type == SettingType::ENUM && setting.valueGetter && setting.valueSetter) {
    if (setting.nameId == StrId::STR_FONT_FAMILY) {
      // Launch font selection submenu instead of cycling
      startActivityForResult(std::make_unique<FontSelectionActivity>(renderer, mappedInput, &sdFontSystem.registry()),
                             [this](const ActivityResult&) {
                               SETTINGS.saveToFile();
                               rebuildSettingsLists();
                             });
      return;
    }
    const size_t optionCount = settingEnumOptionCount(setting);
    if (optionCount == 0) return;
    const uint8_t totalValues = static_cast<uint8_t>(optionCount);
    const uint8_t cur = setting.valueGetter();
    setting.valueSetter((cur + 1) % totalValues);
  } else if (setting.type == SettingType::VALUE && setting.valuePtr != nullptr) {
    openValueOptionPicker(setting);
    return;
  } else if (setting.type == SettingType::ACTION) {
    auto resultHandler = [this](const ActivityResult&) { SETTINGS.saveToFile(); };

    switch (setting.action) {
      case SettingAction::RemapFrontButtons:
        startActivityForResult(std::make_unique<ButtonRemapActivity>(renderer, mappedInput, false), resultHandler);
        break;
      case SettingAction::RemapFrontButtonsReader:
        startActivityForResult(std::make_unique<ButtonRemapActivity>(renderer, mappedInput, true), resultHandler);
        break;
      case SettingAction::CustomiseStatusBar:
        startActivityForResult(std::make_unique<StatusBarSettingsActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::KOReaderSync:
        startActivityForResult(std::make_unique<KOReaderSettingsActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::OPDSBrowser:
        startActivityForResult(std::make_unique<OpdsServerListActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::BluetoothPageTurner:
        startActivityForResult(std::make_unique<BleSettingsActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::Dictionaries:
        startActivityForResult(std::make_unique<DictionariesActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::Network:
        startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput, false),
                               [](const ActivityResult&) {
                                 SETTINGS.saveToFile();
                                 // Settings only manages credentials; no parent needs the connection.
                                 // Cancelled selections already stop WiFi in the picker.
                                 if (WiFi.getMode() == WIFI_MODE_NULL) return;
                                 WiFi.disconnect(false);
                                 delay(30);
                                 if (!WiFi.mode(WIFI_OFF)) {
                                   LOG_ERR("SET", "Failed to stop WiFi after network settings");
                                 }
                               });
        break;
      case SettingAction::BackupStats:
        startActivityForResult(std::make_unique<BackupStatsActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::ResetGlobalStats:
        startActivityForResult(
            std::make_unique<ConfirmationActivity>(renderer, mappedInput, tr(STR_RESET_ALL_TIME_STATS),
                                                   tr(STR_RESET_ALL_TIME_STATS_CONFIRM)),
            [this](const ActivityResult& result) {
              if (!result.isCancelled && !GlobalReadingStats::resetLocal()) {
                LOG_ERR("SET", "Failed to reset all-time reading stats");
              }
              requestUpdate();
            });
        break;
      case SettingAction::ClearCache:
        startActivityForResult(
            std::make_unique<ConfirmationActivity>(
                renderer, mappedInput, tr(STR_CLEAR_READING_CACHE),
                std::string(tr(STR_CLEAR_CACHE_WARNING_1)) + " " + tr(STR_CLEAR_CACHE_WARNING_2)),
            [this, resultHandler](const ActivityResult& result) {
              if (result.isCancelled) {
                requestUpdate();
                return;
              }
              startActivityForResult(std::make_unique<ClearCacheActivity>(renderer, mappedInput), resultHandler);
            });
        break;
      case SettingAction::CheckForUpdates:
        silentRestartToNetwork(NetworkBootTarget::OTA);
        break;
      case SettingAction::SdFirmwareUpdate:
        startActivityForResult(std::make_unique<SdFirmwareUpdateActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::SaveWordList:
        saveWordList();
        break;
      case SettingAction::HyphenationDownload:
        startActivityForResult(std::make_unique<CardFilesDownloadActivity>(
                                   renderer, mappedInput, CardFilesDownloadActivity::Kind::Hyphenation),
                               resultHandler);
        break;
      case SettingAction::DownloadFonts:
        silentRestartToManageFonts();
        break;
      case SettingAction::TtfRendering:
#if CROSSINK_SCALABLE_FONTS
        startActivityForResult(
            std::make_unique<TtfRenderOptionsActivity>(renderer, mappedInput, SETTINGS.sdFontFamilyName, false),
            [this](const ActivityResult& result) {
              if (const auto* options = std::get_if<TtfRenderOptionsResult>(&result.data)) {
                ttfRenderingChanged = ttfRenderingChanged || options->activeFamilyChanged;
              }
              rebuildSettingsLists();
            });
#endif
        break;
      case SettingAction::Language:
        openLanguagePicker();
        break;
      case SettingAction::ReaderFontOptions:
        startActivityForResult(std::make_unique<FontSelectionActivity>(renderer, mappedInput, &sdFontSystem.registry()),
                               [this](const ActivityResult&) {
                                 SETTINGS.saveToFile();
                                 rebuildSettingsLists();
                               });
        break;
      case SettingAction::KeyboardLayouts:
        startActivityForResult(std::make_unique<KeyboardLayoutsActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::ClockSync:
        startActivityForResult(std::make_unique<ClockSyncActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::QuickActions:
        startActivityForResult(std::make_unique<QuickActionsActivity>(renderer, mappedInput), resultHandler);
        break;
      case SettingAction::ReaderPageLayout:
      case SettingAction::ScreenMargin:
      case SettingAction::ControlsPowerButton:
      case SettingAction::ControlsHomeButton:
      case SettingAction::ControlsFrontButtons:
      case SettingAction::ControlsSideButtons:
      case SettingAction::ControlsTapsGestures:
      case SettingAction::ControlsTwoFingerSwipe:
      case SettingAction::ControlsEdgeGestures:
      case SettingAction::ControlsControlCenter:
      case SettingAction::SystemGlobalStats:
      case SettingAction::DisplaySleepScreen:
      case SettingAction::DisplayFrontlight:
      case SettingAction::DisplayDeskTiles:
      case SettingAction::None:
        // Do nothing
        break;
    }
    return;  // Results will be handled in the result handler, so we can return early here
  } else if (setting.type == SettingType::SUBMENU) {
    openSubmenu(setting.action);
    return;
  } else {
    return;
  }

  syncQuickResumeTimeoutForSleepScreen(sleepScreenChanged, quickResumeTimeoutChanged);
  if (isTwoFingerSwipeSetting(setting.valuePtr)) {
    CrossPointSettings::normalizeTwoFingerSwipeActions(SETTINGS, setting.valuePtr);
  }
  QuickActions::settingChanged(SETTINGS, setting.valuePtr);
  SETTINGS.saveToFile();
  // Apply this while `setting` still refers to the current list; rebuilding
  // below clears its backing vector and invalidates the reference.
  applyUiSettingChange(setting.valuePtr);
  rebuildSettingsLists();
  selectedSettingIndex = std::min(selectedSettingIndex, settingsCount);
}

void SettingsActivity::syncQuickResumeTimeoutForSleepScreen(bool sleepScreenChanged, bool quickResumeTimeoutChanged) {
  if (quickResumeTimeoutChanged) {
    preserveQuickResumeTimeoutOn =
        SETTINGS.quickResumeSleepScreen == CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_AFTER_TIMEOUT;
    quickResumeTimeoutAutoEnabled = false;
  }

  if (SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::QUICK_RESUME) {
    if (SETTINGS.quickResumeSleepScreen != CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_AFTER_TIMEOUT) {
      SETTINGS.quickResumeSleepScreen = CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_AFTER_TIMEOUT;
      quickResumeTimeoutAutoEnabled = !preserveQuickResumeTimeoutOn;
    } else if (sleepScreenChanged && !preserveQuickResumeTimeoutOn) {
      quickResumeTimeoutAutoEnabled = true;
    }
    return;
  }

  if (sleepScreenChanged && quickResumeTimeoutAutoEnabled && !preserveQuickResumeTimeoutOn) {
    SETTINGS.quickResumeSleepScreen = CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_NEVER;
    quickResumeTimeoutAutoEnabled = false;
  }
}

void SettingsActivity::openSleepTimeoutPicker() {
  std::vector<uint8_t> minutes = {1, 2, 3, 5, 10, 15, 20, 30, CrossPointSettings::SLEEP_TIMEOUT_NEVER_MINUTES};
  // A time set on the old slider stays in the list.
  const uint8_t current = SETTINGS.sleepTimeoutMinutes;
  const auto at = std::lower_bound(minutes.begin(), minutes.end(), current);
  if (at == minutes.end() || *at != current) minutes.insert(at, current);
  std::vector<std::string> options;
  for (const uint8_t value : minutes) {
    char text[32];
    if (value >= CrossPointSettings::SLEEP_TIMEOUT_NEVER_MINUTES) {
      snprintf(text, sizeof(text), "%s", tr(STR_SLEEP_NEVER));
    } else {
      snprintf(text, sizeof(text), tr(STR_SLEEP_TIMER_VALUE_FORMAT), static_cast<unsigned>(value));
    }
    options.emplace_back(text);
  }
  const int index = static_cast<int>(std::find(minutes.begin(), minutes.end(), current) - minutes.begin());
  optionPopup.show(StrId::STR_TIME_TO_SLEEP, options, index, [this, minutes](const int selected) {
    SETTINGS.sleepTimeoutMinutes = minutes[selected];
    SETTINGS.saveToFile();
    requestUpdate();
  });
  requestUpdate();
}

void SettingsActivity::openLineHeightPicker() {
  startActivityForResult(
      std::make_unique<IntervalSelectionActivity>(
          renderer, mappedInput, "LineHeightInterval", StrId::STR_LINE_SPACING, SETTINGS.lineHeightPercent,
          CrossPointSettings::MIN_LINE_HEIGHT_PERCENT, CrossPointSettings::MAX_LINE_HEIGHT_PERCENT, 1, 5,
          StrId::STR_NONE_OPT, /*readerActivity=*/false,
          /*allowPowerAsConfirm=*/false, /*ignoreInitialConfirmRelease=*/false, /*showPercentValue=*/true,
          StrId::STR_NONE_OPT, /*overrideDisabledReaderTouchscreen=*/false, /*showTouchHeaderBackButton=*/true,
          /*valueFormatter=*/nullptr, /*tapStep=*/5, /*useReaderSlider=*/true,
          IntervalSelectionActivity::ReaderPreviewSetting::LineSpacing),
      [this](const ActivityResult& result) {
        if (!result.isCancelled) {
          SETTINGS.lineHeightPercent = CrossPointSettings::clampedLineHeightPercent(
              static_cast<uint8_t>(std::get<IntervalResult>(result.data).value));
          SETTINGS.saveToFile();
        }
        requestUpdate();
      });
}

void SettingsActivity::openFrontlightScheduleTimePicker(uint16_t CrossPointSettings::* const valuePtr,
                                                        const StrId titleId) {
  const uint16_t storedValue = SETTINGS.*valuePtr;
  startActivityForResult(std::make_unique<FrontlightTimePickerActivity>(renderer, mappedInput, titleId, storedValue),
                         [this, valuePtr](const ActivityResult& result) {
                           if (!result.isCancelled) {
                             SETTINGS.*valuePtr = static_cast<uint16_t>(std::get<IntervalResult>(result.data).value);
                             SETTINGS.saveToFile();
                           }
                           requestUpdate();
                         });
}

void SettingsActivity::openIdleTimeThresholdPicker() {
  const uint16_t current = SETTINGS.getReadingIdleTimeThresholdSeconds();
  std::vector<uint16_t> seconds;
  for (const uint16_t s : {30, 60, 90, 120, 180, 240, 300, 420, 600}) {
    if (s >= CrossPointSettings::MIN_READING_IDLE_TIME_THRESHOLD_SECONDS &&
        s <= CrossPointSettings::MAX_READING_IDLE_TIME_THRESHOLD_SECONDS) {
      seconds.push_back(s);
    }
  }
  // A value saved earlier that is not in the list stays selectable.
  if (std::find(seconds.begin(), seconds.end(), current) == seconds.end()) {
    seconds.push_back(current);
    std::sort(seconds.begin(), seconds.end());
  }
  std::vector<std::string> options;
  for (const uint16_t s : seconds) options.push_back(formatCompactDuration(s));
  const int index = static_cast<int>(std::find(seconds.begin(), seconds.end(), current) - seconds.begin());
  optionPopup.show(StrId::STR_IDLE_TIME_THRESHOLD, options, index, [this, seconds](const int selected) {
    SETTINGS.readingIdleTimeThresholdUnits =
        CrossPointSettings::readingIdleTimeThresholdUnitsForSeconds(seconds[static_cast<size_t>(selected)]);
    SETTINGS.saveToFile();
    rebuildSettingsLists();
    requestUpdate();
  });
  requestUpdate();
}

std::string SettingsActivity::settingValueText(const SettingInfo& setting) {
  if (settingShowsNavigationCaret(setting)) return ">";
  if (setting.type == SettingType::TOGGLE && setting.valuePtr != nullptr) {
    return SETTINGS.*(setting.valuePtr) ? tr(STR_STATE_ON) : tr(STR_STATE_OFF);
  }
  if (setting.type == SettingType::ENUM && setting.valuePtr != nullptr) {
    const uint8_t displayIndex = enumDisplayIndexForRawValue(setting, SETTINGS.*(setting.valuePtr));
    return sideButtonOptionLabel(setting, displayIndex);
  }
  if (setting.type == SettingType::ENUM && setting.valueGetter) {
    return settingEnumOptionLabel(setting, setting.valueGetter());
  }
  if (setting.type == SettingType::VALUE && (setting.valuePtr != nullptr || setting.value16Ptr != nullptr)) {
    return formatSettingValue(setting);
  }
  if (setting.type == SettingType::ACTION && setting.action == SettingAction::Language) {
    return I18N.getLanguageName(I18N.getLanguage());
  }
  if (setting.type == SettingType::STRING) {
    if (setting.nameId == StrId::STR_DEVICE_NAME) return SETTINGS.getEffectiveDeviceName();
    if (setting.stringGetter) return setting.stringGetter();
    if (setting.stringMaxLen > 0) return reinterpret_cast<const char*>(&SETTINGS) + setting.stringOffset;
  }
  return "";
}

void SettingsActivity::settingsScreen(UiApp::ScreenType& screen, void* user) {
  static_cast<SettingsActivity*>(user)->buildSettingsScreen(screen);
}

void SettingsActivity::buildSettingsScreen(UiApp::ScreenType& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const fui::Rect safe = screen.frame().safeRect();
  // setContentMargin() is relative to the bezel-safe rectangle, while the
  // compact header geometry is in absolute screen coordinates.
  const int contentTop = std::max<int>(safe.y, CompactHeader::headerBottomY(metrics) - 1);
  screen.setContentMargin(
      fui::Insets{static_cast<int16_t>(contentTop - safe.y), 0, static_cast<int16_t>(metrics.buttonHintsHeight), 0});

  if (isFileBrowserView()) {
    const int16_t listInset = static_cast<int16_t>(metrics.listInset);
    screen.insetContent(fui::Insets{0, listInset, 0, listInset});
    screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
    visibleRows = settingsCount;
    topIndex = 0;
    for (int i = 0; i < settingsCount; ++i) {
      const auto& setting = (*currentSettings)[i];
      fui::SettingRowProps row;
      row.label = I18N.get(setting.nameId);
      row.action = ACTION_ROW;
      row.valueId = static_cast<int16_t>(i);
      row.labelText = screen.theme().bodyText;
      row.valueText = screen.theme().bodyText;
      row.sidePadding = static_cast<int16_t>(metrics.listSidePadding);
      row.state = showSettingSelection && selectedSettingIndex == i + 1 ? fui::StateSelected : fui::StateNormal;
      if (setting.type == SettingType::TOGGLE && setting.valuePtr != nullptr) {
        fui::ToggleRowProps toggle;
        toggle.row = row;
        toggle.checked = SETTINGS.*(setting.valuePtr);
        toggle.toggleAction = ACTION_ROW;
        toggle.toggleValue = static_cast<int16_t>(i);
        screen.toggleRow(toggle);
      } else {
        std::string value = settingValueText(setting);
        if (value.empty() && settingOpensScreen(setting)) value = ">";
        row.value = value.c_str();
        row.drawChevron = settingOpensScreen(setting) && value != ">";
        row.drawPicker = settingPicksValue(setting);
        screen.settingRow(row);
      }
    }
    return;
  }

  if (inGroupList()) {
    buildGroupList(screen);
    return;
  }
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));

  const StrId submenuTitle = activeSubmenuTitleId();
  if (submenuTitle != StrId::STR_NONE_OPT) {
    fui::TextStyle titleStyle = screen.theme().smallText;
    titleStyle.bold = true;
    titleStyle.maxLines = 1;
    const int16_t titleHeight = screen.target().lineHeight(titleStyle.font);
    fui::Rect titleRect = screen.takeTop(titleHeight, static_cast<int16_t>(metrics.verticalSpacing));
    const int16_t sidePadding = static_cast<int16_t>(metrics.contentSidePadding);
    titleRect.x = static_cast<int16_t>(titleRect.x + sidePadding);
    titleRect.width = static_cast<int16_t>(titleRect.width > sidePadding * 2 ? titleRect.width - sidePadding * 2 : 0);
    screen.target().text(titleRect, I18N.get(submenuTitle), titleStyle);
  }

  if (selectedCategoryIndex == GroupDateTime) drawClockSample(screen);

  // Settings rows. Values are built per render and owned for the draw only.
  const auto& settings = *currentSettings;
  const std::string leftUpLabel = sideButtonGroupLabel(true);
  const std::string rightDownLabel = sideButtonGroupLabel(false);
  std::vector<std::string> values(settings.size());
  std::vector<fui::ListItem> items;
  items.reserve(settings.size());
  for (size_t i = 0; i < settings.size(); i++) {
    values[i] = settingValueText(settings[i]);
    const bool isSectionHeader = settings[i].type == SettingType::SECTION_HEADER;
    if (values[i].empty() && settingOpensScreen(settings[i])) values[i] = ">";
    fui::ListItem item;
    const fui::BitmapRef directionIcon = swipeActionIcon(settings[i].nameId);
    const fui::BitmapRef endpointIcon = frontlightScheduleEndpointIcon(settings[i]);
    const fui::BitmapRef itemIcon = directionIcon ? directionIcon : endpointIcon;
    const char* sectionLabel =
        activeSubmenu == SettingAction::ControlsSideButtons
            ? (settings[i].nameId == StrId::STR_DIR_LEFT ? leftUpLabel.c_str() : rightDownLabel.c_str())
            : I18N.get(settings[i].nameId);
    item.label = isSectionHeader ? uiListSectionHeaderLabel(values[i], sectionLabel)
                                 : (directionIcon ? "" : I18N.get(settings[i].nameId));
    item.icon = itemIcon;
    if (!isSectionHeader && !values[i].empty()) item.value = values[i].c_str();
    item.isHeader = isSectionHeader;
    item.toggle = !isSectionHeader && settings[i].type == SettingType::TOGGLE;
    if (item.toggle) {
      item.toggleChecked = settings[i].valuePtr != nullptr && SETTINGS.*(settings[i].valuePtr) != 0;
      item.value = nullptr;
    }
    item.opens = item.value != nullptr && settingOpensScreen(settings[i]);
    item.picker = item.value != nullptr && settingPicksValue(settings[i]);
    item.actionValue = static_cast<int16_t>(i);
    items.push_back(item);
  }

  fui::ListProps props;
  props.items = items.data();
  props.count = static_cast<uint16_t>(items.size());
  props.selectedIndex = static_cast<int16_t>(selectedSettingIndex - 1);
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  props.valueInset = 8;               // air between the value and the row edge
  // Use FreeInkUI's bodyText default so Settings scales consistently with
  // File Browser, reader menus, and the other list-style screens.
  props.labelText = screen.theme().bodyText;
  props.labelText.maxLines = 2;
  if (activeSubmenu == SettingAction::ControlsSideButtons) {
    props.headerText = screen.theme().smallText;
    props.headerText.bold = true;
  }
  configureUiListSectionHeaders(props, screen.theme());
  const auto rows = configureUiList(props, screen.theme(), screen.body());
  visibleRows = rows > 0 ? rows : 1;
  topIndex = scrollListBy(topIndex, 0, visibleRows, settingsCount);  // clamp to range
  props.topIndex = static_cast<uint16_t>(topIndex);
  screen.list(props);
}

// Date & Time: the time and date as the choices below write them.
void SettingsActivity::drawClockSample(UiApp::ScreenType& screen) {
  calmath::DateTime time;
  if (!clockface::now(time)) return;  // no clock, or never set
  const int width = renderer.getScreenWidth();
  const int lineHeight = renderer.getLineHeight(UI_12_FONT_ID);
  const bool gregorian = SETTINGS.calendarType != CrossPointSettings::CALENDAR_PERSIAN;
  const bool persian = SETTINGS.calendarType != CrossPointSettings::CALENDAR_GREGORIAN;
  char date[64] = {};
  char second[64] = {};
  // Straight from the clock: formatGregorianDateText waits for a sync before it shows a date.
  if (gregorian) {
    formatDateParts(date, sizeof(date), static_cast<uint16_t>(time.date.year), time.date.month, time.date.day,
                    SETTINGS.dateFormat,
                    SETTINGS.dateSeparator == CrossPointSettings::DATE_SEPARATOR_PERIOD
                        ? '.'
                        : SETTINGS.dateSeparator == CrossPointSettings::DATE_SEPARATOR_HYPHEN ? '-' : '/');
  }
  if (persian) formatPersianDateText(time.date, gregorian ? second : date, sizeof(date));
  const int lines = (date[0] != '\0' ? 1 : 0) + (second[0] != '\0' ? 1 : 0);
  const int height = 14 + clockface::compactTimeHeight() + 10 + lines * lineHeight + 12;
  const fui::Rect box = screen.takeTop(static_cast<int16_t>(height), 8);
  renderer.drawRoundedRect(box.x + 20, box.y, width - 40, height, 2, 14, true);
  clockface::drawCompactTime(renderer, box.y + 14, time);
  int y = box.y + 14 + clockface::compactTimeHeight() + 10;
  for (const char* line : {date, second}) {
    if (line[0] == '\0') continue;
    UITheme::drawCenteredText(renderer, Rect{0, y, width, lineHeight}, UI_12_FONT_ID, y, line);
    y += lineHeight;
  }
}

void SettingsActivity::buildGroupList(UiApp::ScreenType& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  // Room for the version footer under the list.
  screen.insetContent(fui::Insets{0, 0,
                                  static_cast<int16_t>(renderer.getLineHeight(SMALL_FONT_ID) + metrics.verticalSpacing +
                                                       systemVersionFooterBottomInset),
                                  0});
  fui::ListItem items[GroupCount];
  for (int i = 0; i < GroupCount; ++i) {
    items[i].label = I18N.get(SETTINGS_GROUPS[i].name);
    items[i].subtitle = I18N.get(SETTINGS_GROUPS[i].description);
    items[i].icon = fui::bitmapFromIcon(*SETTINGS_GROUPS[i].icon);
    items[i].actionValue = static_cast<int16_t>(i);
  }
  fui::ListProps props;
  props.items = items;
  props.count = GroupCount;
  props.selectedIndex = static_cast<int16_t>(groupListIndex);
  props.action = ACTION_GROUP;
  props.inputMask = fui::InputTouch;  // physical buttons stay in loop()
  props.labelText = screen.theme().titleText;
  props.labelText.bold = true;
  props.subtitleText = screen.theme().bodyText;
  const fui::Rect body = screen.body();
  configureUiList(props, screen.theme(), body, UiListRowType::WithSubtitle);
  // The eight groups share the whole screen: bigger rows read and tap more easily.
  const int fillHeight = (body.height - props.rowGap * (GroupCount - 1)) / GroupCount;
  if (fillHeight > props.rowHeight) props.rowHeight = static_cast<int16_t>(fillHeight);
  const auto rows = fui::listVisibleRows(body, props.rowHeight, props.rowGap);
  visibleRows = rows > 0 ? rows : 1;
  topIndex = scrollListBy(topIndex, 0, visibleRows, GroupCount);
  props.topIndex = static_cast<uint16_t>(topIndex);
  screen.list(props);
}

void SettingsActivity::render(RenderLock&&) {
  if (optionPopup.processRender(renderer, mappedInput)) return;

  renderer.clearScreen();

  const auto pageWidth = renderer.getScreenWidth();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const char* title = isFileBrowserView() ? tr(STR_FILE_BROWSER_SETTINGS)
                      : inGroupList()       ? tr(STR_SETTINGS_TITLE)
                                            : I18N.get(SETTINGS_GROUPS[selectedCategoryIndex].name);

  if (mappedInput.hasTouchHardware()) {
    TouchHeaderBackButton::drawCompact(renderer, title, false, !isFileBrowserView());
  } else {
    CompactHeader::drawTitle(renderer, title, true);
  }

  uiReady = false;
  app.render();
  uiReady = true;

  // Keep build information discoverable without crowding the common header.
  if (inGroupList()) {
    drawSystemVersionFooter(renderer, pageWidth, renderer.getScreenHeight(), metrics);
  }

  const bool onSwitch = !inGroupList() && selectedSettingIndex > 0 &&
                        (*currentSettings)[selectedSettingIndex - 1].type == SettingType::TOGGLE;
  const auto confirmLabel = onSwitch ? tr(STR_TOGGLE) : tr(STR_SELECT);

  const bool horizontalFront = !isFileBrowserView() && !deviceUsesHorizontalSideButtonsForMenus(gpio);
  const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), confirmLabel,
                                            (horizontalFront ? tr(STR_DIR_LEFT) : tr(STR_DIR_UP)),
                                            (horizontalFront ? tr(STR_DIR_RIGHT) : tr(STR_DIR_DOWN)));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  // Always use standard refresh for settings screen
  renderer.displayBuffer();
}
