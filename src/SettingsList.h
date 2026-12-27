#pragma once

#include <CrossInkHalFrontlight.h>
#include <HalClock.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalTiltSensor.h>
#include <I18n.h>
#include <SdCardFontRegistry.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "CrossPointSettings.h"
#include "DeviceCapabilities.h"
#include "KOReaderCredentialStore.h"
#include "QuickActions.h"
#include "activities/settings/SettingsActivity.h"
#include "components/UITheme.h"
#include "util/Dictionary.h"
#include "util/DictionaryRegistry.h"
#include "util/FontFamilyLabel.h"
#include "util/FrontlightSchedule.h"

inline std::string fontSizePointLabel(const uint8_t pointSize) { return std::to_string(pointSize) + " pt"; }

inline SettingInfo buildBuiltinFontSizeSetting() {
  SettingInfo s;
  s.nameId = StrId::STR_FONT_SIZE;
  s.type = SettingType::ENUM;
  s.valuePtr = &CrossPointSettings::readerFontPointSize;
  s.key = "fontSize";
  s.category = StrId::STR_CAT_READER;
  s.enumStringValues.reserve(std::size(BUILTIN_READER_FONT_SIZES));
  s.enumRawValues.reserve(std::size(BUILTIN_READER_FONT_SIZES));
  for (uint8_t size : BUILTIN_READER_FONT_SIZES) {
    s.enumStringValues.push_back(fontSizePointLabel(size));
    s.enumRawValues.push_back(size);
  }

  return s;
}

inline SettingInfo buildSdFontSizeSetting(const SdCardFontFamilyInfo& family) {
  SettingInfo s;
  s.nameId = StrId::STR_FONT_SIZE;
  s.type = SettingType::ENUM;
  s.valuePtr = &CrossPointSettings::readerFontPointSize;
  s.key = "fontSize";
  s.category = StrId::STR_CAT_READER;

  const std::vector<uint8_t> sizes = family.availableSizes();
  s.enumStringValues.reserve(sizes.size());
  s.enumRawValues.reserve(sizes.size());
  for (size_t i = 0; i < sizes.size(); i++) {
    s.enumStringValues.push_back(fontSizePointLabel(sizes[i]));
    s.enumRawValues.push_back(sizes[i]);
  }
  return s;
}

inline void removeEnumRawValue(SettingInfo& setting, const uint8_t rawValue) {
  const auto it = std::find(setting.enumRawValues.begin(), setting.enumRawValues.end(), rawValue);
  if (it == setting.enumRawValues.end()) {
    return;
  }

  const size_t index = static_cast<size_t>(std::distance(setting.enumRawValues.begin(), it));
  setting.enumRawValues.erase(it);
  if (index < setting.enumValues.size()) {
    setting.enumValues.erase(setting.enumValues.begin() + index);
  }
}

inline bool settingKeyIs(const SettingInfo& setting, const char* key) {
  return setting.key && std::strcmp(setting.key, key) == 0;
}

inline bool isSideButtonActionSetting(const SettingInfo& setting) {
  return settingKeyIs(setting, "sideButtonUpShort") || settingKeyIs(setting, "sideButtonUpLong") ||
         settingKeyIs(setting, "sideButtonDownShort") || settingKeyIs(setting, "sideButtonDownLong");
}

inline std::string sideButtonOptionLabel(const SettingInfo& setting, const uint8_t displayIndex) {
  if ((settingKeyIs(setting, "shortPwrBtn") || settingKeyIs(setting, "longPwrBtn")) &&
      displayIndex < setting.enumRawValues.size() && setting.enumRawValues[displayIndex] == CrossPointSettings::SLEEP) {
    return std::string(tr(STR_SLEEP)) + "/" + tr(STR_WAKE);
  }
  if (isSideButtonActionSetting(setting) && displayIndex < setting.enumRawValues.size()) {
    const uint8_t action = setting.enumRawValues[displayIndex];
    if (action == CrossPointSettings::SIDE_ROTATE_COUNTERCLOCKWISE ||
        action == CrossPointSettings::SIDE_ROTATE_CLOCKWISE || action == CrossPointSettings::SIDE_ROTATE_FLIP) {
      if (action == CrossPointSettings::SIDE_ROTATE_CLOCKWISE) return tr(STR_ROTATE_CW);
      if (action == CrossPointSettings::SIDE_ROTATE_FLIP) return tr(STR_ROTATE_FLIP);
      return tr(STR_ROTATE_CCW);
    }
  }
  return settingEnumOptionLabel(setting, displayIndex);
}

inline std::string sideButtonGroupLabel(const bool up) {
  return std::string(up ? tr(STR_DIR_LEFT) : tr(STR_DIR_RIGHT)) + "/" + (up ? tr(STR_DIR_UP) : tr(STR_DIR_DOWN));
}

inline SettingInfo buildFontSizeSetting(const SdCardFontRegistry* registry) {
  if (registry && SETTINGS.sdFontFamilyName[0] != '\0') {
    const SdCardFontFamilyInfo* family = registry->findFamily(SETTINGS.sdFontFamilyName);
    if (family && !family->files.empty()) {
      return buildSdFontSizeSetting(*family);
    }
  }
  return buildBuiltinFontSizeSetting();
}

inline uint8_t closestPointSizeIndex(const std::vector<uint8_t>& sizes, const uint8_t targetPointSize) {
  if (sizes.empty()) return 0;

  uint8_t bestIndex = 0;
  uint8_t bestDiff = UINT8_MAX;
  for (size_t i = 0; i < sizes.size(); i++) {
    const uint8_t size = sizes[i];
    const uint8_t diff = size > targetPointSize ? size - targetPointSize : targetPointSize - size;
    if (diff < bestDiff || (diff == bestDiff && size < sizes[bestIndex])) {
      bestIndex = static_cast<uint8_t>(i);
      bestDiff = diff;
    }
  }
  return bestIndex;
}

// Build the font family setting dynamically. When registry is non-null, SD card fonts
// are appended after the built-in fonts. Otherwise only built-in fonts are listed.
inline SettingInfo buildFontFamilySetting(const SdCardFontRegistry* registry) {
  // Built-in font labels (StrId)
  std::vector<StrId> enumValues = {StrId::STR_LEXEND_DECA, StrId::STR_BITTER};
  // Runtime string labels for SD card fonts
  std::vector<std::string> enumStringValues;

  // Reserve: first CrossPointSettings::BUILTIN_FONT_COUNT entries use StrId, rest use strings
  if (registry) {
    const auto& families = registry->getFamilies();
    enumStringValues.reserve(families.size());
    std::transform(families.begin(), families.end(), std::back_inserter(enumStringValues),
                   [](const SdCardFontFamilyInfo& f) { return fontFamilyLabel(f.name, fontFamilyPointSizeRange(f)); });
  }

  // Capture the SD font count for the lambdas
  const int sdFontCount = static_cast<int>(enumStringValues.size());

  // Total option count = built-in + SD card families
  // For the combined enumStringValues: we need all entries as strings (built-in names + SD names)
  // The render code checks enumStringValues first, then enumValues. So we build enumStringValues
  // with all options when SD fonts are present.
  std::vector<std::string> allStringValues;
  if (sdFontCount > 0) {
    constexpr auto builtinRange = BUILTIN_FONT_POINT_SIZE_RANGE;
    allStringValues.push_back(fontFamilyLabel(I18N.get(StrId::STR_LEXEND_DECA), builtinRange));
    allStringValues.push_back(fontFamilyLabel(I18N.get(StrId::STR_BITTER), builtinRange));
    allStringValues.insert(allStringValues.end(), enumStringValues.begin(), enumStringValues.end());
  }

  SettingInfo s;
  s.nameId = StrId::STR_FONT_FAMILY;
  s.type = SettingType::ENUM;
  s.enumValues = std::move(enumValues);
  s.enumStringValues = std::move(allStringValues);
  s.key = "fontFamily";
  s.category = StrId::STR_CAT_READER;

  // Capture registry families by copy for the lambdas
  std::vector<std::string> sdFamilyNames;

  if (registry) {
    const auto& families = registry->getFamilies();
    sdFamilyNames.reserve(families.size());

    std::transform(families.begin(), families.end(), std::back_inserter(sdFamilyNames),
                   [](const SdCardFontFamilyInfo& f) { return f.name; });
  }

  s.valueGetter = [sdFamilyNames]() -> uint8_t {
    // If an SD card font is selected, find its index
    if (SETTINGS.sdFontFamilyName[0] != '\0') {
      for (int i = 0; i < static_cast<int>(sdFamilyNames.size()); i++) {
        if (sdFamilyNames[i] == SETTINGS.sdFontFamilyName) {
          return static_cast<uint8_t>(CrossPointSettings::BUILTIN_FONT_COUNT + i);
        }
      }
      // SD font name not found in registry — fall through to built-in
    }
    return SETTINGS.fontFamily < CrossPointSettings::BUILTIN_FONT_COUNT ? SETTINGS.fontFamily : 0;
  };

  s.valueSetter = [sdFamilyNames, registry](uint8_t v) {
    const uint8_t targetPointSize = SETTINGS.readerFontPointSize;

    if (v < CrossPointSettings::BUILTIN_FONT_COUNT) {
      SETTINGS.fontFamily = v;
      SETTINGS.sdFontFamilyName[0] = '\0';
      SETTINGS.readerFontPointSize = closestBuiltinReaderPointSize(targetPointSize);
    } else {
      int sdIdx = v - CrossPointSettings::BUILTIN_FONT_COUNT;
      if (sdIdx < static_cast<int>(sdFamilyNames.size())) {
        const auto* family = registry ? registry->findFamily(sdFamilyNames[sdIdx]) : nullptr;
        const auto sizes = family ? family->availableSizes() : std::vector<uint8_t>{};
        if (sizes.empty()) return;
        SETTINGS.readerFontPointSize = sizes[closestPointSizeIndex(sizes, targetPointSize)];
        strncpy(SETTINGS.sdFontFamilyName, sdFamilyNames[sdIdx].c_str(), sizeof(SETTINGS.sdFontFamilyName) - 1);
        SETTINGS.sdFontFamilyName[sizeof(SETTINGS.sdFontFamilyName) - 1] = '\0';
      }
    }
  };

  return s;
}

inline SettingInfo buildDictionaryFontFamilySetting(const SdCardFontRegistry* registry) {
  SettingInfo s;
  s.nameId = StrId::STR_DICTIONARY_FONT;
  s.type = SettingType::ENUM;
  s.key = "dictionaryFont";
  s.category = StrId::STR_CAT_READER;
  s.enumStringValues.push_back(I18N.get(StrId::STR_USE_READER_FONT));

  std::vector<std::string> familyNames;
  if (registry) {
    const auto& families = registry->getFamilies();
    familyNames.reserve(families.size());
    s.enumStringValues.reserve(families.size() + 1);
    for (const auto& family : families) {
      familyNames.push_back(family.name);
      s.enumStringValues.push_back(family.name);
    }
  }

  s.valueGetter = [familyNames]() -> uint8_t {
    for (size_t i = 0; i < familyNames.size(); ++i) {
      if (familyNames[i] == SETTINGS.dictionarySdFontFamilyName) return static_cast<uint8_t>(i + 1);
    }
    return 0;
  };
  s.valueSetter = [familyNames](const uint8_t value) {
    if (value == 0 || value > familyNames.size()) {
      SETTINGS.dictionarySdFontFamilyName[0] = '\0';
      SETTINGS.dictionaryFontPointSize = 0;
      return;
    }
    strncpy(SETTINGS.dictionarySdFontFamilyName, familyNames[value - 1].c_str(),
            sizeof(SETTINGS.dictionarySdFontFamilyName) - 1);
    SETTINGS.dictionarySdFontFamilyName[sizeof(SETTINGS.dictionarySdFontFamilyName) - 1] = '\0';
  };
  return s;
}

inline SettingInfo buildDictionaryFontSizeSetting(const SdCardFontRegistry* registry) {
  SettingInfo s;
  s.nameId = StrId::STR_DICTIONARY_FONT_SIZE;
  s.type = SettingType::ENUM;
  s.valuePtr = &CrossPointSettings::dictionaryFontPointSize;
  s.key = "dictionaryFontSize";
  s.category = StrId::STR_CAT_READER;
  s.enumStringValues.push_back(I18N.get(StrId::STR_USE_READER_FONT_SIZE));
  s.enumRawValues.push_back(0);

  if (!registry) return s;
  // With no dedicated dictionary family, a non-zero dictionary size applies
  // to the reader's SD-card family. Built-in reader fonts have no selectable
  // files, so they deliberately retain just the "use reader size" entry.
  const char* familyName =
      SETTINGS.dictionarySdFontFamilyName[0] != '\0' ? SETTINGS.dictionarySdFontFamilyName : SETTINGS.sdFontFamilyName;
  if (familyName[0] == '\0') return s;
  const auto* family = registry->findFamily(familyName);
  if (!family) return s;

  const auto sizes = family->availableSizes();
  s.enumStringValues.reserve(sizes.size() + 1);
  s.enumRawValues.reserve(sizes.size() + 1);
  for (const uint8_t pointSize : sizes) {
    s.enumStringValues.push_back(fontSizePointLabel(pointSize));
    s.enumRawValues.push_back(pointSize);
  }
  return s;
}

inline SettingInfo buildDictionarySetting(const DictionaryRegistry* dictRegistry) {
  SettingInfo s;
  s.nameId = StrId::STR_DICTIONARY;
  s.type = SettingType::ENUM;
  s.key = "dictionary";
  s.category = StrId::STR_CAT_READER;
  s.enumStringValues.push_back(I18N.get(StrId::STR_DICT_NONE));

  std::vector<DictionaryEntry> entries;
  if (dictRegistry) {
    entries = dictRegistry->getEntries();
    s.enumStringValues.reserve(entries.size() + 1);
    for (const auto& entry : entries) {
      s.enumStringValues.push_back(entry.name);
    }
  }

  s.valueGetter = [entries]() -> uint8_t {
    const std::string activePath = Dictionary::readDictPath();
    if (activePath.empty()) {
      return 0;
    }
    for (size_t i = 0; i < entries.size(); i++) {
      if (entries[i].basePath == activePath) {
        return static_cast<uint8_t>(i + 1);
      }
    }
    return 0;
  };

  s.valueSetter = [entries](uint8_t v) {
    if (v == 0) {
      Dictionary::saveGlobalDictPath("");
      return;
    }
    const size_t entryIndex = static_cast<size_t>(v - 1);
    if (entryIndex < entries.size()) {
      Dictionary::saveGlobalDictPath(entries[entryIndex].basePath.c_str());
    }
  };

  return s;
}

inline SettingInfo buildSleepScreenSetting() {
  SettingInfo s = SettingInfo::Enum(
      StrId::STR_SLEEP_SCREEN, &CrossPointSettings::sleepScreen,
      {StrId::STR_NONE_OPT, StrId::STR_DARK, StrId::STR_LIGHT, StrId::STR_CUSTOM, StrId::STR_COVER,
       StrId::STR_COVER_CUSTOM, StrId::STR_PAGE_OVERLAY, StrId::STR_READING_STATS, StrId::STR_THEME_MINIMAL,
       StrId::STR_THEME_MINIMAL_STATS, StrId::STR_THEME_DASHBOARD, StrId::STR_SLEEP_CLOCK,
       StrId::STR_QUICK_RESUME},
      "sleepScreen", StrId::STR_CAT_DISPLAY);
  s.withEnumRawValues({
      static_cast<uint8_t>(CrossPointSettings::BLANK),
      static_cast<uint8_t>(CrossPointSettings::DARK),
      static_cast<uint8_t>(CrossPointSettings::LIGHT),
      static_cast<uint8_t>(CrossPointSettings::CUSTOM),
      static_cast<uint8_t>(CrossPointSettings::COVER),
      static_cast<uint8_t>(CrossPointSettings::COVER_CUSTOM),
      static_cast<uint8_t>(CrossPointSettings::OVERLAY),
      static_cast<uint8_t>(CrossPointSettings::READING_STATS_SLEEP),
      static_cast<uint8_t>(CrossPointSettings::MINIMAL_SLEEP),
      static_cast<uint8_t>(CrossPointSettings::MINIMAL_STATS_SLEEP),
      static_cast<uint8_t>(CrossPointSettings::DASHBOARD_SLEEP),
      static_cast<uint8_t>(CrossPointSettings::CLOCK_SLEEP),
      static_cast<uint8_t>(CrossPointSettings::QUICK_RESUME),
  });
  return s;
}

enum class ShortcutOptionCatalog { PowerButton, ButtonChord, LongPress, HomeButton, SideButton };

constexpr uint8_t SHORTCUT_OPTION_UNAVAILABLE = UINT8_MAX;

inline uint8_t shortcutRawValue(const ShortcutOptionCatalog catalog, const CrossPointSettings::SHORT_PWRBTN action) {
  using Action = CrossPointSettings::SHORT_PWRBTN;
  using LongPress = CrossPointSettings::LONG_PRESS_MENU_ACTION;
  using Chord = CrossPointSettings::POWER_CHORD_ACTION;

  switch (catalog) {
    case ShortcutOptionCatalog::PowerButton:
    case ShortcutOptionCatalog::SideButton:
      return static_cast<uint8_t>(action);
    case ShortcutOptionCatalog::ButtonChord:
      switch (action) {
        case Action::IGNORE:
          return Chord::CHORD_DISABLED;
        case Action::SLEEP:
          return Chord::CHORD_SLEEP;
        case Action::PAGE_TURN:
          return Chord::CHORD_PAGE_TURN;
        case Action::PREVIOUS_PAGE:
          return Chord::CHORD_PREVIOUS_PAGE;
        case Action::TOGGLE_BOOKMARK:
          return Chord::CHORD_TOGGLE_BOOKMARK;
        case Action::READING_STATS:
          return Chord::CHORD_READING_STATS;
        case Action::MARK_FINISHED:
          return Chord::CHORD_MARK_FINISHED;
        case Action::FORCE_REFRESH:
          return Chord::CHORD_FORCE_REFRESH;
        case Action::TOGGLE_FONT:
          return Chord::CHORD_TOGGLE_FONT;
        case Action::TOGGLE_GUIDE_DOTS:
          return Chord::CHORD_TOGGLE_GUIDE_DOTS;
        case Action::TOGGLE_FOCUS_READING:
          return Chord::CHORD_TOGGLE_FOCUS_READING;
        case Action::CYCLE_PAGE_TURN:
          return Chord::CHORD_CYCLE_PAGE_TURN;
        case Action::SYNC_PROGRESS:
          return Chord::CHORD_SYNC_PROGRESS;
        case Action::NEARBY_POSITION_SYNC:
          return Chord::CHORD_NEARBY_POSITION_SYNC;
        case Action::LIBRARY:
          return Chord::CHORD_LIBRARY;
        case Action::FILE_TRANSFER:
          return Chord::CHORD_FILE_TRANSFER;
        case Action::CALIBRE_WIRELESS:
          return Chord::CHORD_CALIBRE_WIRELESS;
        case Action::JOIN_NETWORK:
          return Chord::CHORD_JOIN_NETWORK;
        case Action::CREATE_HOTSPOT:
          return Chord::CHORD_CREATE_HOTSPOT;
        case Action::SCREENSHOT:
          return Chord::CHORD_SCREENSHOT;
        case Action::TOGGLE_DARK_MODE:
          return Chord::CHORD_TOGGLE_DARK_MODE;
        case Action::FOOTNOTES:
          return Chord::CHORD_FOOTNOTES;
        case Action::FILE_BROWSER:
          return Chord::CHORD_FILE_BROWSER;
        case Action::CREATE_CLIPPING:
          return Chord::CHORD_CREATE_CLIPPING;
        case Action::LOOKUP_WORD:
          return Chord::CHORD_LOOKUP_WORD;
        case Action::TOGGLE_HOME_BUTTON_IN_READER:
          return Chord::CHORD_TOGGLE_HOME_BUTTON;
        case Action::QUICK_ACTIONS:
          return Chord::CHORD_QUICK_ACTIONS;
        case Action::TOGGLE_FRONTLIGHT:
          return Chord::CHORD_TOGGLE_FRONTLIGHT;
        case Action::TOGGLE_TOUCHSCREEN:
          return Chord::CHORD_TOGGLE_TOUCHSCREEN;
        case Action::QUICK_LOCK:
          return Chord::CHORD_QUICK_LOCK;
        case Action::TOGGLE_TILT_PAGE_TURN:
          return SHORTCUT_OPTION_UNAVAILABLE;
        default:
          return SHORTCUT_OPTION_UNAVAILABLE;
      }
      break;
    case ShortcutOptionCatalog::LongPress:
      switch (action) {
        case Action::IGNORE:
          return LongPress::LONG_MENU_OFF;
        case Action::SLEEP:
          return LongPress::LONG_MENU_SLEEP;
        case Action::TOGGLE_BOOKMARK:
          return LongPress::LONG_MENU_TOGGLE_BOOKMARK;
        case Action::READING_STATS:
          return LongPress::LONG_MENU_READING_STATS;
        case Action::MARK_FINISHED:
          return LongPress::LONG_MENU_MARK_FINISHED;
        case Action::FORCE_REFRESH:
          return LongPress::LONG_MENU_REFRESH_SCREEN;
        case Action::TOGGLE_FONT:
          return LongPress::LONG_MENU_CHANGE_FONT;
        case Action::TOGGLE_GUIDE_DOTS:
          return LongPress::LONG_MENU_TOGGLE_GUIDE_DOTS;
        case Action::TOGGLE_FOCUS_READING:
          return LongPress::LONG_MENU_TOGGLE_FOCUS;
        case Action::CYCLE_PAGE_TURN:
          return LongPress::LONG_MENU_CYCLE_PAGE_TURN;
        case Action::TOGGLE_TILT_PAGE_TURN:
          return LongPress::LONG_MENU_TOGGLE_TILT_PAGE_TURN;
        case Action::SYNC_PROGRESS:
          return LongPress::LONG_MENU_SYNC_PROGRESS;
        case Action::FILE_TRANSFER:
          return LongPress::LONG_MENU_FILE_TRANSFER;
        case Action::CALIBRE_WIRELESS:
          return LongPress::LONG_MENU_CALIBRE_WIRELESS;
        case Action::JOIN_NETWORK:
          return LongPress::LONG_MENU_JOIN_NETWORK;
        case Action::CREATE_HOTSPOT:
          return LongPress::LONG_MENU_CREATE_HOTSPOT;
        case Action::SCREENSHOT:
          return LongPress::LONG_MENU_SCREENSHOT;
        case Action::TOGGLE_DARK_MODE:
          return LongPress::LONG_MENU_TOGGLE_DARK_MODE;
        case Action::FOOTNOTES:
          return LongPress::LONG_MENU_FOOTNOTES;
        case Action::FILE_BROWSER:
          return LongPress::LONG_MENU_FILE_BROWSER;
        case Action::CREATE_CLIPPING:
          return LongPress::LONG_MENU_CREATE_CLIPPING;
        case Action::LOOKUP_WORD:
          return LongPress::LONG_MENU_LOOKUP_WORD;
        case Action::QUICK_ACTIONS:
          return LongPress::LONG_MENU_QUICK_ACTIONS;
        case Action::QUICK_LOCK:
          return LongPress::LONG_MENU_QUICK_LOCK;
        case Action::LIBRARY:
          return LongPress::LONG_MENU_LIBRARY;
        case Action::PAGE_TURN:
        case Action::PREVIOUS_PAGE:
        case Action::NEARBY_POSITION_SYNC:
        case Action::TOGGLE_HOME_BUTTON_IN_READER:
        case Action::TOGGLE_FRONTLIGHT:
        case Action::TOGGLE_TOUCHSCREEN:
          return SHORTCUT_OPTION_UNAVAILABLE;
        default:
          return SHORTCUT_OPTION_UNAVAILABLE;
      }
      break;
    case ShortcutOptionCatalog::HomeButton:
      switch (action) {
        case Action::TOGGLE_TILT_PAGE_TURN:
        case Action::TOGGLE_HOME_BUTTON_IN_READER:
        case Action::TOGGLE_FRONTLIGHT:
          return SHORTCUT_OPTION_UNAVAILABLE;
        default:
          return static_cast<uint8_t>(action);
      }
  }

  return SHORTCUT_OPTION_UNAVAILABLE;
}

inline void appendShortcutOptions(SettingInfo& setting, const ShortcutOptionCatalog catalog) {
  const size_t extraOptions = catalog == ShortcutOptionCatalog::PowerButton ? 2 : 0;
  setting.enumValues.reserve(QuickActions::shortcutActionOrder.size() + 4 + extraOptions);
  setting.enumRawValues.reserve(QuickActions::shortcutActionOrder.size() + 4 + extraOptions);

  if (catalog == ShortcutOptionCatalog::HomeButton) {
    // VARAGH: Back (one step; from a book it returns Home) and Home (straight
    // to the Home screen) are separate choices.
    setting.enumValues.push_back(StrId::STR_BACK);
    setting.enumRawValues.push_back(CrossPointSettings::HOME_BUTTON_BACK_HOME);
    setting.enumValues.push_back(StrId::STR_HOME);
    setting.enumRawValues.push_back(CrossPointSettings::HOME_BUTTON_HOME);
    if (Frontlight.present()) {
      setting.enumValues.push_back(StrId::STR_TOGGLE_FRONTLIGHT);
      setting.enumRawValues.push_back(CrossPointSettings::HOME_BUTTON_TOGGLE_FRONTLIGHT);
    }
    setting.enumValues.push_back(StrId::STR_READER_MENU);
    setting.enumRawValues.push_back(CrossPointSettings::HOME_BUTTON_READER_MENU);
  }

  for (const auto action : QuickActions::shortcutActionOrder) {
    if (!QuickActions::isActionAvailable(static_cast<uint8_t>(action))) continue;
    const uint8_t rawValue = shortcutRawValue(catalog, action);
    if (rawValue == SHORTCUT_OPTION_UNAVAILABLE) continue;
    setting.enumValues.push_back(QuickActions::actionLabel(static_cast<uint8_t>(action)));
    setting.enumRawValues.push_back(rawValue);
    if (catalog == ShortcutOptionCatalog::PowerButton && action == CrossPointSettings::SLEEP) {
      setting.enumValues.push_back(StrId::STR_SLEEP);
      setting.enumRawValues.push_back(CrossPointSettings::SLEEP_ONLY);
      setting.enumValues.push_back(StrId::STR_WAKE);
      setting.enumRawValues.push_back(CrossPointSettings::WAKE_ONLY);
    }
  }
}

inline SettingInfo buildShortcutSetting(const StrId nameId, uint8_t CrossPointSettings::* const valuePtr,
                                        const char* const key, const ShortcutOptionCatalog catalog) {
  SettingInfo setting = SettingInfo::Enum(nameId, valuePtr, std::vector<StrId>{}, key, StrId::STR_CAT_CONTROLS);
  appendShortcutOptions(setting, catalog);
  return setting;
}

inline SettingInfo buildHomeButtonActionSetting(const StrId nameId, uint8_t CrossPointSettings::* const valuePtr,
                                                const char* const key) {
  return buildShortcutSetting(nameId, valuePtr, key, ShortcutOptionCatalog::HomeButton);
}

inline SettingInfo buildSideButtonActionSetting(const StrId nameId, uint8_t CrossPointSettings::* const valuePtr,
                                                const char* const key) {
  SettingInfo setting = buildShortcutSetting(nameId, valuePtr, key, ShortcutOptionCatalog::SideButton);
  constexpr std::pair<CrossPointSettings::SIDE_BUTTON_ACTION, StrId> readerActions[] = {
      {CrossPointSettings::SIDE_PREVIOUS_CHAPTER, StrId::STR_PREVIOUS_CHAPTER},
      {CrossPointSettings::SIDE_NEXT_CHAPTER, StrId::STR_NEXT_CHAPTER},
      {CrossPointSettings::SIDE_INCREASE_FONT, StrId::STR_INCREASE_FONT_SIZE},
      {CrossPointSettings::SIDE_DECREASE_FONT, StrId::STR_DECREASE_FONT_SIZE},
      {CrossPointSettings::SIDE_ROTATE_COUNTERCLOCKWISE, StrId::STR_LONG_PRESS_BEHAVIOR_ORIENTATION},
      {CrossPointSettings::SIDE_ROTATE_CLOCKWISE, StrId::STR_LONG_PRESS_BEHAVIOR_ORIENTATION},
      {CrossPointSettings::SIDE_ROTATE_FLIP, StrId::STR_LONG_PRESS_BEHAVIOR_ORIENTATION},
  };
  for (const auto& [action, label] : readerActions) {
    setting.enumValues.push_back(label);
    setting.enumRawValues.push_back(action);
  }
  return setting;
}

// Shared settings list used by both the device settings UI and the web settings API.
// Each entry has a key (for JSON API) and category (for grouping).
// ACTION-type entries and entries without a key are device-only.
//
// The static list is constructed exactly once (master's optimization, #1086 +
// #1636) so the per-entry SettingInfo cost is paid once. Read-only consumers
// can use it directly; mutable device UI lists use getSettingsList(), which
// returns an owned copy and can add SD-card font and dictionary options.
// Four edge gesture entries are compiled only for touch devices.
inline constexpr size_t BASE_SETTINGS_CAPACITY = 105 + (CROSSINK_APP_CAP_TOUCH ? 4 : 0);

inline std::vector<SettingInfo> buildBaseSettingsList() {
  {  // this block only keeps the indentation CrossInk has, for easy merges
    std::vector<SettingInfo> v;
    // Reserve the maximum final size. Growing this process-lifetime vector
    // would otherwise leave it holding roughly twice the memory it needs.
    v.reserve(BASE_SETTINGS_CAPACITY);
    auto add = [&v](SettingInfo setting) { v.push_back(std::move(setting)); };

    // --- Display ---
    add(buildSleepScreenSetting());
    add(SettingInfo::Enum(StrId::STR_SLEEP_COVER_MODE, &CrossPointSettings::sleepScreenCoverMode,
                          {StrId::STR_FIT, StrId::STR_CROP}, "sleepScreenCoverMode", StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Enum(StrId::STR_SLEEP_COVER_FILTER, &CrossPointSettings::sleepScreenCoverFilter,
                          {StrId::STR_NONE_OPT, StrId::STR_FILTER_CONTRAST, StrId::STR_INVERTED},
                          "sleepScreenCoverFilter", StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Toggle(StrId::STR_QUICK_RESUME_TIMEOUT, &CrossPointSettings::quickResumeSleepScreen,
                            "quickResumeSleepScreen", StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Enum(StrId::STR_HIDE_BATTERY, &CrossPointSettings::hideBatteryPercentage,
                          {StrId::STR_SHOWN_EVERYWHERE, StrId::STR_SHOWN_OUTSIDE_BOOKS, StrId::STR_NEVER},
                          "hideBatteryPercentage",
                          StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Enum(StrId::STR_HIDE_CLOCK, &CrossPointSettings::hideClock,
                          {StrId::STR_NEVER, StrId::STR_IN_READER, StrId::STR_ALWAYS}, "hideClock",
                          StrId::STR_CAT_DISPLAY)
            .withEnumRawValues({CrossPointSettings::HIDE_CLOCK_NEVER, CrossPointSettings::HIDE_CLOCK_IN_READER,
                                CrossPointSettings::HIDE_CLOCK_ALWAYS}));
    add(SettingInfo::Toggle(StrId::STR_CLOCK_OUTSIDE_READER, &CrossPointSettings::showClockOutsideReader,
                            "showClockOutsideReader", StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Enum(StrId::STR_CALENDAR, &CrossPointSettings::calendarType,
                          {StrId::STR_CAL_GREGORIAN, StrId::STR_CAL_PERSIAN, StrId::STR_CAL_BOTH}, "calendarType",
                          StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Enum(StrId::STR_REFRESH_FREQ, &CrossPointSettings::refreshFrequency,
                          {StrId::STR_PAGES_1, StrId::STR_PAGES_5, StrId::STR_PAGES_10, StrId::STR_PAGES_15,
                           StrId::STR_PAGES_30, StrId::STR_NEVER},
                          "refreshFrequency", StrId::STR_CAT_DISPLAY)
            .withEnumRawValues({CrossPointSettings::REFRESH_1, CrossPointSettings::REFRESH_5,
                                CrossPointSettings::REFRESH_10, CrossPointSettings::REFRESH_15,
                                CrossPointSettings::REFRESH_30, CrossPointSettings::REFRESH_NEVER}));
    add(SettingInfo::Toggle(StrId::STR_NIGHT_MODE, &CrossPointSettings::screenInverted, "screenInverted",
                            StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Enum(StrId::STR_UI_THEME, &CrossPointSettings::uiTheme,
                          {StrId::STR_THEME_CLASSIC, StrId::STR_THEME_MINIMAL, StrId::STR_THEME_DASHBOARD,
                           StrId::STR_THEME_LYRA, StrId::STR_THEME_LYRA_EXTENDED, StrId::STR_THEME_LYRA_CAROUSEL,
                           StrId::STR_THEME_ROUNDEDRAFF, StrId::STR_THEME_COVER_GRID, StrId::STR_THEME_DESK},
                          "uiTheme", StrId::STR_CAT_DISPLAY)
            .withEnumRawValues({CrossPointSettings::UI_THEME::CLASSIC, CrossPointSettings::UI_THEME::MINIMAL,
                                CrossPointSettings::UI_THEME::DASHBOARD, CrossPointSettings::UI_THEME::LYRA,
                                CrossPointSettings::UI_THEME::LYRA_3_COVERS,
                                CrossPointSettings::UI_THEME::LYRA_CAROUSEL, CrossPointSettings::UI_THEME::ROUNDEDRAFF,
                                CrossPointSettings::UI_THEME::COVER_GRID, CrossPointSettings::UI_THEME::DESK}));
    add(SettingInfo::Enum(StrId::STR_ROW_HEIGHT, &CrossPointSettings::compactRows,
                          {StrId::STR_ROW_ROOMY, StrId::STR_ROW_COMPACT}, "compactRows", StrId::STR_CAT_DISPLAY));
    {
      const std::vector<StrId> deskChoices = {StrId::STR_CC_EMPTY,       StrId::STR_DESK_FILES,   StrId::STR_LIBRARY,
                                              StrId::STR_HIGHLIGHTS_HUB, StrId::STR_APPS,         StrId::STR_DESK_TRANSFER,
                                              StrId::STR_SETTINGS_TITLE, StrId::STR_DESK_STATS,   StrId::STR_OPDS_BROWSER};
      static_assert(CrossPointSettings::DESK_TILE_COUNT == 9, "keep deskChoices in enum order");
      add(SettingInfo::Enum(StrId::STR_DESK_TILE_1, &CrossPointSettings::deskTile1, deskChoices, "deskTile1",
                            StrId::STR_CAT_DISPLAY));
      add(SettingInfo::Enum(StrId::STR_DESK_TILE_2, &CrossPointSettings::deskTile2, deskChoices, "deskTile2",
                            StrId::STR_CAT_DISPLAY));
      add(SettingInfo::Enum(StrId::STR_DESK_TILE_3, &CrossPointSettings::deskTile3, deskChoices, "deskTile3",
                            StrId::STR_CAT_DISPLAY));
      add(SettingInfo::Enum(StrId::STR_DESK_TILE_4, &CrossPointSettings::deskTile4, deskChoices, "deskTile4",
                            StrId::STR_CAT_DISPLAY));
      add(SettingInfo::Enum(StrId::STR_DESK_TILE_5, &CrossPointSettings::deskTile5, deskChoices, "deskTile5",
                            StrId::STR_CAT_DISPLAY));
      add(SettingInfo::Enum(StrId::STR_DESK_TILE_6, &CrossPointSettings::deskTile6, deskChoices, "deskTile6",
                            StrId::STR_CAT_DISPLAY));
    }
    add(SettingInfo::Enum(StrId::STR_UI_SCALE, &CrossPointSettings::uiScale, {StrId::STR_SMALL, StrId::STR_LARGE},
                          "uiScale", StrId::STR_CAT_DISPLAY)
            .withEnumRawValues({CrossPointSettings::UI_SCALE_SMALL, CrossPointSettings::UI_SCALE_LARGE}));
    add(SettingInfo::Toggle(StrId::STR_LIBRARY_USE_METADATA, &CrossPointSettings::libraryUseMetadata,
                            "libraryUseMetadata", StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Toggle(StrId::STR_SUNLIGHT_FADING_FIX, &CrossPointSettings::fadingFix, "fadingFix",
                            StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Toggle(StrId::STR_FAST_SCREEN_LINK, &CrossPointSettings::fastScreenLink, "fastScreenLink",
                            StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Toggle(StrId::STR_RESTORE_LIGHT_ON_WAKE, &CrossPointSettings::frontlightRestoreOnWake,
                            "frontlightRestoreOnWake", StrId::STR_CAT_DISPLAY));
    // Kept in the shared catalog for persistence and the web API. On-device,
    // these values are presented only by Display > Frontlight.
    add(SettingInfo::Toggle(StrId::STR_FRONTLIGHT_SCHEDULE, &CrossPointSettings::frontlightScheduleEnabled,
                            "frontlightScheduleEnabled", StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Value16(StrId::STR_START, &CrossPointSettings::frontlightScheduleStart,
                             {0, FrontlightSchedule::kUnsetTimeOfDay, 1}, "frontlightScheduleStart",
                             StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Value16(StrId::STR_END, &CrossPointSettings::frontlightScheduleEnd,
                             {0, FrontlightSchedule::kUnsetTimeOfDay, 1}, "frontlightScheduleEnd",
                             StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Toggle(StrId::STR_NIGHT_LIGHT, &CrossPointSettings::frontlightNightEnabled,
                            "frontlightNightEnabled", StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Value16(StrId::STR_NIGHT_FROM, &CrossPointSettings::frontlightNightStart,
                             {0, FrontlightSchedule::kMinutesPerDay - 1, 1}, "frontlightNightStart",
                             StrId::STR_CAT_DISPLAY));
    add(SettingInfo::Value16(StrId::STR_NIGHT_UNTIL, &CrossPointSettings::frontlightNightEnd,
                             {0, FrontlightSchedule::kMinutesPerDay - 1, 1}, "frontlightNightEnd",
                             StrId::STR_CAT_DISPLAY));
    {
      // Control Center buttons: the same choices for every slot.
      const std::vector<StrId> ccChoices = {
          StrId::STR_CC_EMPTY,        StrId::STR_CC_TAP_TO_LOOK_UP, StrId::STR_CC_WIFI,
          StrId::STR_CC_DARK,         StrId::STR_CC_TOUCH_LOCK,     StrId::STR_CC_LIGHT,
          StrId::STR_CC_NIGHT_LIGHT,  StrId::STR_CC_GUIDE_DOTS,     StrId::STR_CC_FOCUS_READING,
          StrId::STR_CC_REFRESH,      StrId::STR_CC_SYNC,           StrId::STR_CC_SLEEP,
          StrId::STR_CC_SETTINGS,     StrId::STR_CC_READING_STATS,  StrId::STR_CC_LIBRARY,
          StrId::STR_CC_APPS,         StrId::STR_CC_FILE_TRANSFER,  StrId::STR_CC_ROTATE};
      static_assert(CrossPointSettings::CONTROL_CENTER_BUTTON_COUNT == 18, "keep ccChoices in enum order");
      add(SettingInfo::Enum(StrId::STR_CC_SLOT_1, &CrossPointSettings::ccSlot1, ccChoices, "ccSlot1",
                            StrId::STR_CAT_CONTROLS));
      add(SettingInfo::Enum(StrId::STR_CC_SLOT_2, &CrossPointSettings::ccSlot2, ccChoices, "ccSlot2",
                            StrId::STR_CAT_CONTROLS));
      add(SettingInfo::Enum(StrId::STR_CC_SLOT_3, &CrossPointSettings::ccSlot3, ccChoices, "ccSlot3",
                            StrId::STR_CAT_CONTROLS));
      add(SettingInfo::Enum(StrId::STR_CC_SLOT_4, &CrossPointSettings::ccSlot4, ccChoices, "ccSlot4",
                            StrId::STR_CAT_CONTROLS));
      add(SettingInfo::Enum(StrId::STR_CC_SLOT_5, &CrossPointSettings::ccSlot5, ccChoices, "ccSlot5",
                            StrId::STR_CAT_CONTROLS));
      add(SettingInfo::Enum(StrId::STR_CC_SLOT_6, &CrossPointSettings::ccSlot6, ccChoices, "ccSlot6",
                            StrId::STR_CAT_CONTROLS));
      add(SettingInfo::Enum(StrId::STR_CC_SLOT_7, &CrossPointSettings::ccSlot7, ccChoices, "ccSlot7",
                            StrId::STR_CAT_CONTROLS));
      add(SettingInfo::Enum(StrId::STR_CC_SLOT_8, &CrossPointSettings::ccSlot8, ccChoices, "ccSlot8",
                            StrId::STR_CAT_CONTROLS));
    }

    // --- Reader ---
    // Built-in font-family entry. Replaced per-call with a registry-aware
    // version when SD fonts are installed.
    add(SettingInfo::Enum(StrId::STR_FONT_FAMILY, &CrossPointSettings::fontFamily,
                          {StrId::STR_LEXEND_DECA, StrId::STR_BITTER}, "fontFamily", StrId::STR_CAT_READER));
    add(buildBuiltinFontSizeSetting());
    add(SettingInfo::Enum(StrId::STR_SD_FONT_SIZE_RANGE, &CrossPointSettings::sdFontSizeRange,
                          {StrId::STR_FONT_RANGE_TEENSY, StrId::STR_FONT_RANGE_TINY, StrId::STR_FONT_RANGE_XLARGE,
                           StrId::STR_FONT_RANGE_ALL},
                          "sdFontSizeRange", StrId::STR_CAT_READER)
            .withEnumRawValues({CrossPointSettings::SD_FONT_RANGE_TEENSY, CrossPointSettings::SD_FONT_RANGE_TINY,
                                CrossPointSettings::SD_FONT_RANGE_XLARGE, CrossPointSettings::SD_FONT_RANGE_ALL}));
    add(SettingInfo::Value(StrId::STR_LINE_SPACING, &CrossPointSettings::lineHeightPercent,
                           {CrossPointSettings::MIN_LINE_HEIGHT_PERCENT, CrossPointSettings::MAX_LINE_HEIGHT_PERCENT,
                            CrossPointSettings::LINE_HEIGHT_PERCENT_STEP},
                           "lineHeightPercent", StrId::STR_CAT_READER));
    add(SettingInfo::Value(StrId::STR_WORD_SPACING, &CrossPointSettings::wordSpacing,
                           {0, CrossPointSettings::MAX_WORD_SPACING, 1}, "wordSpacing", StrId::STR_CAT_READER));
    add(SettingInfo::Value(StrId::STR_LETTER_SPACING, &CrossPointSettings::letterSpacing,
                           {0, CrossPointSettings::MAX_LETTER_SPACING, 1}, "letterSpacing", StrId::STR_CAT_READER));
    add(SettingInfo::Enum(
            StrId::STR_ORIENTATION, &CrossPointSettings::orientation,
            {StrId::STR_PORTRAIT, StrId::STR_LANDSCAPE_CW, StrId::STR_LANDSCAPE_CCW, StrId::STR_ORIENTATION_INVERTED},
            "orientation", StrId::STR_CAT_READER)
            .withEnumRawValues({CrossPointSettings::PORTRAIT, CrossPointSettings::LANDSCAPE_CW,
                                CrossPointSettings::LANDSCAPE_CCW, CrossPointSettings::INVERTED}));
    add(SettingInfo::Submenu(StrId::STR_SCREEN_MARGIN, SettingAction::ScreenMargin));
    add(SettingInfo::Value(StrId::STR_TOP_BOTTOM, &CrossPointSettings::screenMarginVertical,
                           {CrossPointSettings::MIN_SCREEN_MARGIN, CrossPointSettings::MAX_SCREEN_MARGIN,
                            CrossPointSettings::SCREEN_MARGIN_SMALL_STEP},
                           "screenMarginVertical", StrId::STR_CAT_READER));
    add(SettingInfo::Value(StrId::STR_LEFT_RIGHT, &CrossPointSettings::screenMarginHorizontal,
                           {CrossPointSettings::MIN_SCREEN_MARGIN, CrossPointSettings::MAX_SCREEN_MARGIN,
                            CrossPointSettings::SCREEN_MARGIN_SMALL_STEP},
                           "screenMarginHorizontal", StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_PUBLISHER_PAGE_NUMBERS, &CrossPointSettings::publisherPageNumbers,
                            "publisherPageNumbers", StrId::STR_CAT_READER));
    add(SettingInfo::Enum(
        StrId::STR_PARA_ALIGNMENT, &CrossPointSettings::paragraphAlignment,
        {StrId::STR_JUSTIFY, StrId::STR_ALIGN_LEFT, StrId::STR_CENTER, StrId::STR_ALIGN_RIGHT, StrId::STR_BOOK_S_STYLE},
        "paragraphAlignment", StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_EMBEDDED_STYLE, &CrossPointSettings::embeddedStyle, "embeddedStyle",
                            StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_HYPHENATION, &CrossPointSettings::hyphenationEnabled, "hyphenationEnabled",
                            StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_TEXT_AA, &CrossPointSettings::textAntiAliasing, "textAntiAliasing",
                            StrId::STR_CAT_READER));
#if (defined(FREEINK_DEVICE_X4PRO) && FREEINK_DEVICE_X4PRO) || \
    (defined(FREEINK_DEVICE_X4CLASSIC) && FREEINK_DEVICE_X4CLASSIC)
    add(SettingInfo::Toggle(StrId::STR_SINGLE_REFRESH_TEXT, &CrossPointSettings::singleRefreshText, "singleRefreshText",
                            StrId::STR_CAT_READER));
#endif
    add(SettingInfo::Enum(StrId::STR_TEXT_DARKNESS, &CrossPointSettings::textDarkness,
                          {StrId::STR_HOLD_NORMAL, StrId::STR_DARK, StrId::STR_DARKER}, "textDarkness",
                          StrId::STR_CAT_READER));
    add(SettingInfo::Enum(StrId::STR_IMAGES, &CrossPointSettings::imageRendering,
                          {StrId::STR_IMAGES_DISPLAY, StrId::STR_IMAGES_PLACEHOLDER, StrId::STR_IMAGES_SUPPRESS},
                          "imageRendering", StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_TOUCH_READER_CONTROLS, &CrossPointSettings::touchReaderControls,
                            "touchReaderControls", StrId::STR_CAT_READER));
    add(SettingInfo::Enum(StrId::STR_WORD_SELECT_HOLD, &CrossPointSettings::wordSelectHold,
                          {StrId::STR_HOLD_FAST, StrId::STR_HOLD_NORMAL, StrId::STR_HOLD_SLOW, StrId::STR_HOLD_VERY_SLOW},
                          "wordSelectHold", StrId::STR_CAT_READER));
    // VARAGH: in the order of CrossPointSettings::WORD_HOLD_ACTION.
    add(SettingInfo::Enum(
        StrId::STR_WORD_HOLD_ACTION, &CrossPointSettings::wordHoldAction,
        {StrId::STR_LOOKUP_SHORT, StrId::STR_WORD_HOLD_ASK, StrId::STR_SAVE_CLIPPING, StrId::STR_ADD_TO},
        "wordHoldAction", StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_TAP_TO_LOOK_UP, &CrossPointSettings::tapToLookUp, "tapToLookUp",
                            StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_LOOK_IN_OTHER_DICTS, &CrossPointSettings::lookInOtherDictionaries,
                            "lookInOtherDictionaries", StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_FOOTNOTE_POPUP, &CrossPointSettings::footnotePopup, "footnotePopup",
                            StrId::STR_CAT_READER));
    // VARAGH: only on the boards where Wi-Fi fits next to an open book.
    if constexpr (HalPowerManager::LOW_POWER_FREQ >= 80) {
      add(SettingInfo::Toggle(StrId::STR_ONLINE_WIFI_ALWAYS, &CrossPointSettings::onlineDictWifiAlwaysOn,
                              "onlineDictWifiAlwaysOn", StrId::STR_CAT_READER));
    }
    add(SettingInfo::Value16(StrId::STR_DICTIONARIES, &CrossPointSettings::readingLanguages, {0, 0x0FFF, 1},
                             "readingLanguages"));
    add(SettingInfo::Toggle(StrId::STR_DISABLE_TOUCHSCREEN, &CrossPointSettings::disableReaderTouchscreen,
                            "disableReaderTouchscreen", StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_EXTRA_SPACING, &CrossPointSettings::extraParagraphSpacing,
                            "extraParagraphSpacing", StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_FORCE_PARAGRAPH_INDENTS, &CrossPointSettings::forceParagraphIndents,
                            "forceParagraphIndents", StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_FOCUS_READING, &CrossPointSettings::focusReadingEnabled, "focusReadingEnabled",
                            StrId::STR_CAT_READER));
    add(SettingInfo::Toggle(StrId::STR_GUIDE_READING, &CrossPointSettings::guideReadingEnabled, "guideReadingEnabled",
                            StrId::STR_CAT_READER));
    add(SettingInfo::Enum(StrId::STR_INDEXING_METHOD, &CrossPointSettings::indexingMethod,
                          {StrId::STR_INDEXING_INCREMENTAL, StrId::STR_INDEXING_FULL_SECTION,
                           StrId::STR_INDEXING_AUTOMATIC},
                          "indexingMethod", StrId::STR_CAT_READER));

    // --- Controls ---
    add(SettingInfo::Toggle(StrId::STR_PINCH_FONT_RESIZE, &CrossPointSettings::pinchFontResizeEnabled,
                            "pinchFontResizeEnabled", StrId::STR_CAT_CONTROLS));
    add(SettingInfo::Toggle(StrId::STR_TWO_FINGER_ROTATION, &CrossPointSettings::twoFingerRotationEnabled,
                            "twoFingerRotationEnabled", StrId::STR_CAT_CONTROLS));
    const std::vector<StrId> twoFingerSwipeActions = {
        StrId::STR_NOT_SET,          StrId::STR_INCREASE_BRIGHTNESS, StrId::STR_DECREASE_BRIGHTNESS,
        StrId::STR_INCREASE_WARMTH,  StrId::STR_DECREASE_WARMTH,     StrId::STR_NEXT_CHAPTER,
        StrId::STR_PREVIOUS_CHAPTER, StrId::STR_INCREASE_FONT_SIZE,  StrId::STR_DECREASE_FONT_SIZE,
    };
    const std::vector<uint8_t> twoFingerSwipeActionValues = {
        CrossPointSettings::TWO_FINGER_SWIPE_NOT_SET,
        CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_BRIGHTNESS,
        CrossPointSettings::TWO_FINGER_SWIPE_DECREASE_BRIGHTNESS,
        CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_WARMTH,
        CrossPointSettings::TWO_FINGER_SWIPE_DECREASE_WARMTH,
        CrossPointSettings::TWO_FINGER_SWIPE_NEXT_CHAPTER,
        CrossPointSettings::TWO_FINGER_SWIPE_PREVIOUS_CHAPTER,
        CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_FONT_SIZE,
        CrossPointSettings::TWO_FINGER_SWIPE_DECREASE_FONT_SIZE,
    };
    add(SettingInfo::Enum(StrId::STR_TWO_FINGER_SWIPE_UP, &CrossPointSettings::twoFingerSwipeUp, twoFingerSwipeActions,
                          "twoFingerSwipeUp", StrId::STR_CAT_CONTROLS)
            .withEnumRawValues(twoFingerSwipeActionValues));
    add(SettingInfo::Enum(StrId::STR_TWO_FINGER_SWIPE_DOWN, &CrossPointSettings::twoFingerSwipeDown,
                          twoFingerSwipeActions, "twoFingerSwipeDown", StrId::STR_CAT_CONTROLS)
            .withEnumRawValues(twoFingerSwipeActionValues));
    add(SettingInfo::Enum(StrId::STR_TWO_FINGER_SWIPE_LEFT, &CrossPointSettings::twoFingerSwipeLeft,
                          twoFingerSwipeActions, "twoFingerSwipeLeft", StrId::STR_CAT_CONTROLS)
            .withEnumRawValues(twoFingerSwipeActionValues));
    add(SettingInfo::Enum(StrId::STR_TWO_FINGER_SWIPE_RIGHT, &CrossPointSettings::twoFingerSwipeRight,
                          twoFingerSwipeActions, "twoFingerSwipeRight", StrId::STR_CAT_CONTROLS)
            .withEnumRawValues(twoFingerSwipeActionValues));
#if defined(CROSSINK_APP_CAP_TOUCH) && CROSSINK_APP_CAP_TOUCH
    add(SettingInfo::Enum(StrId::STR_LEFT_EDGE_UP, &CrossPointSettings::leftEdgeUp, twoFingerSwipeActions, "leftEdgeUp",
                          StrId::STR_CAT_CONTROLS)
            .withEnumRawValues(twoFingerSwipeActionValues));
    add(SettingInfo::Enum(StrId::STR_LEFT_EDGE_DOWN, &CrossPointSettings::leftEdgeDown, twoFingerSwipeActions,
                          "leftEdgeDown", StrId::STR_CAT_CONTROLS)
            .withEnumRawValues(twoFingerSwipeActionValues));
    add(SettingInfo::Enum(StrId::STR_RIGHT_EDGE_UP, &CrossPointSettings::rightEdgeUp, twoFingerSwipeActions,
                          "rightEdgeUp", StrId::STR_CAT_CONTROLS)
            .withEnumRawValues(twoFingerSwipeActionValues));
    add(SettingInfo::Enum(StrId::STR_RIGHT_EDGE_DOWN, &CrossPointSettings::rightEdgeDown, twoFingerSwipeActions,
                          "rightEdgeDown", StrId::STR_CAT_CONTROLS)
            .withEnumRawValues(twoFingerSwipeActionValues));
#endif
    add(buildSideButtonActionSetting(StrId::STR_SHORT_PWR_BTN, &CrossPointSettings::sideButtonUpShort,
                                     "sideButtonUpShort"));
    add(buildSideButtonActionSetting(StrId::STR_LONG_PRESS_ACTION, &CrossPointSettings::sideButtonUpLong,
                                     "sideButtonUpLong"));
    add(buildSideButtonActionSetting(StrId::STR_SHORT_PWR_BTN, &CrossPointSettings::sideButtonDownShort,
                                     "sideButtonDownShort"));
    add(buildSideButtonActionSetting(StrId::STR_LONG_PRESS_ACTION, &CrossPointSettings::sideButtonDownLong,
                                     "sideButtonDownLong"));
    add(SettingInfo::Enum(StrId::STR_LONG_PRESS_ACTION, &CrossPointSettings::longPressButtonBehavior,
                          {StrId::STR_LONG_PRESS_BEHAVIOR_OFF, StrId::STR_LONG_PRESS_BEHAVIOR_SKIP,
                           StrId::STR_CHANGE_FONT_SIZE, StrId::STR_LONG_PRESS_BEHAVIOR_ORIENTATION},
                          "longPressButtonBehavior", StrId::STR_CAT_CONTROLS)
            .withEnumRawValues({CrossPointSettings::OFF, CrossPointSettings::CHAPTER_SKIP,
                                CrossPointSettings::FONT_SIZE_CHANGE, CrossPointSettings::ORIENTATION_CHANGE}));
    add(buildShortcutSetting(StrId::STR_SHORT_PWR_BTN, &CrossPointSettings::shortPwrBtn, "shortPwrBtn",
                             ShortcutOptionCatalog::PowerButton));
    add(buildShortcutSetting(StrId::STR_LONG_PRESS_ACTION, &CrossPointSettings::longPwrBtn, "longPwrBtn",
                             ShortcutOptionCatalog::PowerButton));
    add(buildShortcutSetting(StrId::STR_POWER_BUTTON_CHORD, &CrossPointSettings::powerChordAction, "powerChordAction",
                             ShortcutOptionCatalog::ButtonChord));
    add(buildShortcutSetting(StrId::STR_SIDE_BUTTON_CHORD, &CrossPointSettings::sideButtonChordAction,
                             "sideButtonChordAction", ShortcutOptionCatalog::ButtonChord));
    add(SettingInfo::Enum(StrId::STR_IN_READER, &CrossPointSettings::homeButtonInReaderEnabled,
                          {StrId::STR_ENABLED, StrId::STR_DISABLED}, "homeButtonInReaderEnabled",
                          StrId::STR_CAT_CONTROLS)
            .withEnumRawValues({1, 0}));
    add(buildHomeButtonActionSetting(StrId::STR_HOME_BUTTON_TAP, &CrossPointSettings::homeButtonTapAction,
                                     "homeButtonTapAction"));
    add(buildHomeButtonActionSetting(StrId::STR_HOME_BUTTON_DOUBLE_TAP, &CrossPointSettings::homeButtonDoubleTapAction,
                                     "homeButtonDoubleTapAction"));
    add(buildHomeButtonActionSetting(StrId::STR_LONG_PRESS_ACTION, &CrossPointSettings::homeButtonLongPressAction,
                                     "homeButtonLongPressAction"));
    add(buildShortcutSetting(StrId::STR_LONG_PRESS_MENU_ACTION, &CrossPointSettings::longPressMenuAction,
                             "longPressMenuAction", ShortcutOptionCatalog::LongPress));
    add(buildShortcutSetting(StrId::STR_LONG_PRESS_BACK_ACTION, &CrossPointSettings::longPressBackAction,
                             "longPressBackAction", ShortcutOptionCatalog::LongPress));
    add(SettingInfo::Toggle(StrId::STR_PWR_BTN_FOOTNOTE_BACK, &CrossPointSettings::pwrBtnFootnoteBack,
                            "pwrBtnFootnoteBack", StrId::STR_CAT_CONTROLS));
    add(SettingInfo::Enum(StrId::STR_NEXT_PAGE, &CrossPointSettings::pageTurnGesture,
                          {StrId::STR_TAP_AND_SWIPE, StrId::STR_TAP_ONLY, StrId::STR_SWIPE_ONLY,
                           StrId::STR_INVERTED_TAP, StrId::STR_DISABLED},
                          "pageTurnGesture", StrId::STR_CAT_CONTROLS));
    add(SettingInfo::Enum(StrId::STR_PREV_PAGE, &CrossPointSettings::previousPageGesture,
                          {StrId::STR_TAP_AND_SWIPE, StrId::STR_TAP_ONLY, StrId::STR_SWIPE_ONLY,
                           StrId::STR_INVERTED_TAP, StrId::STR_DISABLED},
                          "previousPageGesture", StrId::STR_CAT_CONTROLS));
    add(SettingInfo::Toggle(StrId::STR_RTL_MIRROR_PAGE_TURNS, &CrossPointSettings::rtlBookMirrorPageTurns,
                            "rtlBookMirrorPageTurns", StrId::STR_CAT_CONTROLS));
    add(SettingInfo::Toggle(StrId::STR_TAP_HIDE_STATUS_BAR, &CrossPointSettings::tapToHideStatusBar,
                            "tapToHideStatusBar", StrId::STR_CAT_CONTROLS));

    // --- System ---
    add(SettingInfo::String(StrId::STR_DEVICE_NAME, SETTINGS.deviceName, sizeof(SETTINGS.deviceName), "deviceName",
                            StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Value(
        StrId::STR_TIME_TO_SLEEP, &CrossPointSettings::sleepTimeoutMinutes,
        {CrossPointSettings::MIN_SLEEP_TIMEOUT_MINUTES, CrossPointSettings::MAX_SLEEP_TIMEOUT_MINUTES, 1},
        "sleepTimeoutMinutes", StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Toggle(StrId::STR_CUSTOM_BOOTSCREEN, &CrossPointSettings::customBootscreenEnabled,
                            "customBootscreenEnabled", StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Toggle(StrId::STR_SHOW_HIDDEN_FILES, &CrossPointSettings::showHiddenFiles, "showHiddenFiles",
                            StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Toggle(StrId::STR_HIDE_FILE_EXTENSION, &CrossPointSettings::hideFileExtension, "hideFileExtension",
                            StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Enum(StrId::STR_FILE_BROWSER_DISPLAY, &CrossPointSettings::fileBrowserDisplay,
                          {StrId::STR_FILE_BROWSER_DISPLAY_1_LINE, StrId::STR_FILE_BROWSER_DISPLAY_2_LINES},
                          "fileBrowserDisplay", StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Toggle(StrId::STR_REMOVE_READ_FROM_RECENTS, &CrossPointSettings::removeReadBooksFromRecents,
                            "removeReadBooksFromRecents", StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Toggle(StrId::STR_MOVE_FINISHED_TO_READ, &CrossPointSettings::moveFinishedToReadFolder,
                            "moveFinishedToReadFolder", StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Toggle(StrId::STR_AUTO_BACKUP_STATS, &CrossPointSettings::autoBackupStats, "autoBackupStats",
                            StrId::STR_CAT_SYSTEM));
    // Persisted and available to the web settings API, but category-less because
    // the on-device editor lives under System > OPDS Servers.
    add(SettingInfo::String(StrId::STR_OPDS_DOWNLOAD_FOLDER, SETTINGS.opdsDownloadFolder,
                            sizeof(SETTINGS.opdsDownloadFolder), "opdsDownloadFolder"));
    // Persisted here, but edited from the nearby receive screen's folder picker.
    add(SettingInfo::String(StrId::STR_NEARBY_RECEIVE_FOLDER, SETTINGS.nearbyReceiveFolder,
                            sizeof(SETTINGS.nearbyReceiveFolder), "nearbyReceiveFolder"));
    add(SettingInfo::Value(StrId::STR_IDLE_TIME_THRESHOLD, &CrossPointSettings::readingIdleTimeThresholdUnits,
                           {CrossPointSettings::MIN_READING_IDLE_TIME_THRESHOLD_UNITS,
                            CrossPointSettings::MAX_READING_IDLE_TIME_THRESHOLD_UNITS, 1},
                           "readingIdleTimeThresholdUnits", StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Toggle(StrId::STR_TRACK_READING_STATS, &CrossPointSettings::trackReadingStats, "trackReadingStats",
                            StrId::STR_CAT_SYSTEM));

    // Frontlight quick-panel state: persisted + web-exposed, category-less so
    // it stays off the Settings screen (edited from the swipe-down panel).
    add(SettingInfo::Value(StrId::STR_BRIGHTNESS, &CrossPointSettings::frontlightBrightness, {0, 100, 5},
                           "frontlightBrightness"));
    add(SettingInfo::Value(StrId::STR_WARMTH, &CrossPointSettings::frontlightWarmth, {0, 100, 5}, "frontlightWarmth"));
    add(SettingInfo::Toggle(StrId::STR_FRONTLIGHT, &CrossPointSettings::frontlightOn, "frontlightOn"));
    add(SettingInfo::Value(StrId::STR_BRIGHTNESS, &CrossPointSettings::frontlightOtherBrightness, {0, 100, 1},
                           "frontlightOtherBrightness"));
    add(SettingInfo::Value(StrId::STR_WARMTH, &CrossPointSettings::frontlightOtherWarmth, {0, 100, 1},
                           "frontlightOtherWarmth"));
    add(SettingInfo::Toggle(StrId::STR_NIGHT_LIGHT, &CrossPointSettings::frontlightLiveIsNight,
                            "frontlightLiveIsNight"));

    // --- KOReader Sync (web-only, uses KOReaderCredentialStore) ---
    add(SettingInfo::DynamicString(
        StrId::STR_KOREADER_USERNAME, [] { return KOREADER_STORE.getUsername(); },
        [](const std::string& v) {
          KOREADER_STORE.setCredentials(v, KOREADER_STORE.getPassword());
          KOREADER_STORE.saveToFile();
        },
        "koUsername", StrId::STR_KOREADER_SYNC));
    add(SettingInfo::DynamicString(
        StrId::STR_KOREADER_PASSWORD, [] { return KOREADER_STORE.getPassword(); },
        [](const std::string& v) {
          KOREADER_STORE.setCredentials(KOREADER_STORE.getUsername(), v);
          KOREADER_STORE.saveToFile();
        },
        "koPassword", StrId::STR_KOREADER_SYNC));
    add(SettingInfo::DynamicString(
        StrId::STR_SYNC_SERVER_URL, [] { return KOREADER_STORE.getServerUrl(); },
        [](const std::string& v) {
          KOREADER_STORE.setServerUrl(v);
          KOREADER_STORE.saveToFile();
        },
        "koServerUrl", StrId::STR_KOREADER_SYNC));
    add(SettingInfo::DynamicEnum(
        StrId::STR_DOCUMENT_MATCHING, {StrId::STR_FILENAME, StrId::STR_BINARY},
        [] { return static_cast<uint8_t>(KOREADER_STORE.getMatchMethod()); },
        [](uint8_t v) {
          KOREADER_STORE.setMatchMethod(static_cast<DocumentMatchMethod>(v));
          KOREADER_STORE.saveToFile();
        },
        "koMatchMethod", StrId::STR_KOREADER_SYNC));
    add(SettingInfo::DynamicEnum(
        StrId::STR_SEND_METADATA, {StrId::STR_STATE_OFF, StrId::STR_STATE_ON},
        [] { return static_cast<uint8_t>(KOREADER_STORE.getSendMetadata()); },
        [](uint8_t v) {
          KOREADER_STORE.setSendMetadata(v != 0);
          KOREADER_STORE.saveToFile();
        },
        "koSendMetadata", StrId::STR_KOREADER_SYNC));

    add(SettingInfo::DynamicEnum(
        StrId::STR_SYNC_BEHAVIOR, {StrId::STR_ASK_EVERY_TIME, StrId::STR_SMART_SYNC},
        [] { return static_cast<uint8_t>(KOREADER_STORE.getSyncBehavior()); },
        [](uint8_t v) {
          KOREADER_STORE.setSyncBehavior(static_cast<KOReaderSyncBehavior>(v));
          KOREADER_STORE.saveToFile();
        },
        "koSyncBehavior", StrId::STR_KOREADER_SYNC));

    // Legacy fields stay in JSON for one-time status bar migration; the web
    // editor uses /api/status-bars instead of exposing these controls.
    add(SettingInfo::Toggle(StrId::STR_CHAPTER_PAGE_COUNT, &CrossPointSettings::statusBarChapterPageCount,
                            "statusBarChapterPageCount", StrId::STR_STATUS_BARS));
    add(SettingInfo::Toggle(StrId::STR_STABLE_PAGE_NUMBERS, &CrossPointSettings::stablePageNumbers, "stablePageNumbers",
                            StrId::STR_STATUS_BARS));
    add(SettingInfo::Toggle(StrId::STR_BOOK_PROGRESS_PERCENTAGE, &CrossPointSettings::statusBarBookProgressPercentage,
                            "statusBarBookProgressPercentage", StrId::STR_STATUS_BARS));
    add(SettingInfo::Enum(StrId::STR_PERCENTAGE_FORMAT, &CrossPointSettings::statusBarBookPercentageFormat,
                          {StrId::STR_PERCENTAGE_FORMAT_WHOLE, StrId::STR_PERCENTAGE_FORMAT_ONE_DECIMAL,
                           StrId::STR_PERCENTAGE_FORMAT_TWO_DECIMALS},
                          "statusBarBookPercentageFormat", StrId::STR_STATUS_BARS));
    add(SettingInfo::Enum(StrId::STR_PROGRESS_BAR, &CrossPointSettings::statusBarProgressBar,
                          {StrId::STR_HIDE, StrId::STR_BOOK, StrId::STR_CHAPTER}, "statusBarProgressBar",
                          StrId::STR_STATUS_BARS)
            .withEnumRawValues({CrossPointSettings::HIDE_PROGRESS, CrossPointSettings::BOOK_PROGRESS,
                                CrossPointSettings::CHAPTER_PROGRESS}));
    add(SettingInfo::Enum(StrId::STR_PROGRESS_BAR_THICKNESS, &CrossPointSettings::statusBarProgressBarThickness,
                          {StrId::STR_PROGRESS_BAR_THIN, StrId::STR_PROGRESS_BAR_MEDIUM, StrId::STR_PROGRESS_BAR_THICK},
                          "statusBarProgressBarThickness", StrId::STR_STATUS_BARS));
    add(SettingInfo::Enum(StrId::STR_TITLE, &CrossPointSettings::statusBarTitle,
                          {StrId::STR_HIDE, StrId::STR_BOOK, StrId::STR_CHAPTER}, "statusBarTitle",
                          StrId::STR_STATUS_BARS)
            .withEnumRawValues(
                {CrossPointSettings::HIDE_TITLE, CrossPointSettings::BOOK_TITLE, CrossPointSettings::CHAPTER_TITLE}));
    add(SettingInfo::Enum(StrId::STR_TIME_LEFT, &CrossPointSettings::statusBarTimeLeft,
                          {StrId::STR_HIDE, StrId::STR_CHAPTER, StrId::STR_BOOK}, "statusBarTimeLeft",
                          StrId::STR_STATUS_BARS));
    add(SettingInfo::Toggle(StrId::STR_BATTERY, &CrossPointSettings::statusBarBattery, "statusBarBattery",
                            StrId::STR_STATUS_BARS));
    add(SettingInfo::Enum(StrId::STR_XTC_STATUS_BAR, &CrossPointSettings::xtcStatusBarMode,
                          {StrId::STR_HIDE, StrId::STR_BOTTOM, StrId::STR_TOP, StrId::STR_STATUS_BAR_BOTH},
                          "xtcStatusBarMode", StrId::STR_STATUS_BARS));
    // Clock detail entries live under System > Device in the device UI.
    // Range 0..104 = quarter-hour steps from UTC-12:00 to UTC+14:00, biased by 48.
    add(SettingInfo::Toggle(StrId::STR_CLOCK_AUTO_ZONE, &CrossPointSettings::clockAutoZone, "clockAutoZone",
                            StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Toggle(StrId::STR_LIVE_CLOCK, &CrossPointSettings::liveClock, "liveClock",
                            StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Value(StrId::STR_CLOCK_UTC_OFFSET, &CrossPointSettings::clockUtcOffsetQ, {0, 104, 1},
                           "clockUtcOffsetQ", StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Enum(StrId::STR_CLOCK_DST, &CrossPointSettings::clockDstRule,
                          {StrId::STR_STATE_OFF, StrId::STR_CLOCK_DST_EU, StrId::STR_CLOCK_DST_US}, "clockDstRule",
                          StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Enum(StrId::STR_CLOCK_FORMAT, &CrossPointSettings::clockFormat,
                          {StrId::STR_CLOCK_FORMAT_24H, StrId::STR_CLOCK_FORMAT_12H}, "clockFormat",
                          StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Enum(StrId::STR_DATE_FORMAT, &CrossPointSettings::dateFormat,
                          {StrId::STR_DATE_FORMAT_MONTH_DAY_YEAR_LONG, StrId::STR_DATE_FORMAT_DAY_MONTH_YEAR_LONG,
                           StrId::STR_DATE_FORMAT_MONTH_DAY_YEAR_NUMERIC, StrId::STR_DATE_FORMAT_DAY_MONTH_YEAR_NUMERIC,
                           StrId::STR_DATE_FORMAT_YEAR_MONTH_DAY_NUMERIC, StrId::STR_DATE_FORMAT_MONTH_DAY_NUMERIC,
                           StrId::STR_DATE_FORMAT_DAY_MONTH_NUMERIC, StrId::STR_DATE_FORMAT_MONTH_DAY_LONG,
                           StrId::STR_DATE_FORMAT_DAY_MONTH_LONG},
                          "dateFormat", StrId::STR_CAT_SYSTEM));
    add(SettingInfo::Enum(
        StrId::STR_DATE_SEPARATOR, &CrossPointSettings::dateSeparator,
        {StrId::STR_DATE_SEPARATOR_PERIOD, StrId::STR_DATE_SEPARATOR_HYPHEN, StrId::STR_DATE_SEPARATOR_SLASH},
        "dateSeparator", StrId::STR_CAT_SYSTEM));
    // Persistence flag for NTP debounce. Resetting from the web UI forces a re-sync
    // on next WiFi connect, which is useful when crossing time zones.
    add(SettingInfo::Toggle(StrId::STR_CLOCK_SYNCED, &CrossPointSettings::clockHasBeenSynced, "clockHasBeenSynced",
                            StrId::STR_CAT_SYSTEM));
    // Only show tilt page turn settings when the active device has a supported IMU.
    if (QuickActions::supportsTiltPageTurn()) {
      auto shortPowerButtonIt = std::find_if(
          v.begin(), v.end(), [](const SettingInfo& setting) { return settingKeyIs(setting, "shortPwrBtn"); });
      if (shortPowerButtonIt != v.end()) {
        auto insertPos = v.insert(shortPowerButtonIt + 1,
                                  SettingInfo::Toggle(StrId::STR_TILT_PAGE_TURN, &CrossPointSettings::tiltPageTurn,
                                                      "tiltPageTurn", StrId::STR_CAT_CONTROLS));
        v.insert(
            insertPos + 1,
            SettingInfo::Enum(StrId::STR_TILT_PAGE_TURN_DIRECTION, &CrossPointSettings::tiltPageTurnDirection,
#if CROSSINK_APP_DEVICE_X4CLASSIC || defined(SIMULATOR_DEVICE_X4_CLASSIC)
                              // X4 Classic's X-axis has the opposite sign from the original X3 calibration.
                              // Keep the stored direction, but name its physical motion accurately.
                              {StrId::STR_TILT_DIRECTION_LEFT_RIGHT_INVERTED, StrId::STR_TILT_DIRECTION_LEFT_RIGHT,
                               StrId::STR_TILT_DIRECTION_FORWARD_BACK, StrId::STR_TILT_DIRECTION_FORWARD_BACK_INVERTED},
#else
                              {StrId::STR_TILT_DIRECTION_LEFT_RIGHT, StrId::STR_TILT_DIRECTION_LEFT_RIGHT_INVERTED,
                               StrId::STR_TILT_DIRECTION_FORWARD_BACK, StrId::STR_TILT_DIRECTION_FORWARD_BACK_INVERTED},
#endif
                              "tiltPageTurnDirection", StrId::STR_CAT_CONTROLS));
      }
    } else {
      for (auto& setting : v) {
        if (settingKeyIs(setting, "shortPwrBtn") || settingKeyIs(setting, "longPwrBtn")) {
          removeEnumRawValue(setting, static_cast<uint8_t>(CrossPointSettings::TOGGLE_TILT_PAGE_TURN));
        } else if (setting.nameId == StrId::STR_LONG_PRESS_MENU_ACTION ||
                   setting.nameId == StrId::STR_LONG_PRESS_BACK_ACTION) {
          removeEnumRawValue(setting, static_cast<uint8_t>(CrossPointSettings::LONG_MENU_TOGGLE_TILT_PAGE_TURN));
        }
      }
    }

    if (!gpio.deviceIsX3()) {
      auto sleepScreenIt =
          std::find_if(v.begin(), v.end(), [](const SettingInfo& s) { return s.nameId == StrId::STR_SLEEP_SCREEN; });
      if (sleepScreenIt != v.end()) {
        removeEnumRawValue(*sleepScreenIt, static_cast<uint8_t>(CrossPointSettings::MINIMAL_STATS_SLEEP));
      }
    }
    return v;
  }
}

inline const std::vector<SettingInfo>& getBaseSettingsList() {
  static const std::vector<SettingInfo> baseList = buildBaseSettingsList();
  return baseList;
}

inline std::vector<SettingInfo> getSettingsList(const SdCardFontRegistry* registry = nullptr,
                                                const DictionaryRegistry* dictRegistry = nullptr) {
  std::vector<SettingInfo> v = getBaseSettingsList();
  if (!SETTINGS.shouldTrackReadingStats()) {
    for (auto& setting : v) {
      if (setting.valuePtr == &CrossPointSettings::sleepScreen) {
        removeEnumRawValue(setting, static_cast<uint8_t>(CrossPointSettings::READING_STATS_SLEEP));
        removeEnumRawValue(setting, static_cast<uint8_t>(CrossPointSettings::MINIMAL_STATS_SLEEP));
      } else if (setting.valuePtr == &CrossPointSettings::shortPwrBtn ||
                 setting.valuePtr == &CrossPointSettings::longPwrBtn ||
                 setting.valuePtr == &CrossPointSettings::homeButtonTapAction ||
                 setting.valuePtr == &CrossPointSettings::homeButtonDoubleTapAction ||
                 setting.valuePtr == &CrossPointSettings::homeButtonLongPressAction ||
                 isSideButtonActionSetting(setting)) {
        removeEnumRawValue(setting, CrossPointSettings::READING_STATS);
      } else if (setting.valuePtr == &CrossPointSettings::powerChordAction ||
                 setting.valuePtr == &CrossPointSettings::sideButtonChordAction) {
        removeEnumRawValue(setting,
                           shortcutRawValue(ShortcutOptionCatalog::ButtonChord, CrossPointSettings::READING_STATS));
      } else if (setting.valuePtr == &CrossPointSettings::longPressMenuAction ||
                 setting.valuePtr == &CrossPointSettings::longPressBackAction) {
        removeEnumRawValue(setting, static_cast<uint8_t>(CrossPointSettings::LONG_MENU_READING_STATS));
      }
    }
  }
  const bool hasTouch = gpio.hasTouch();
  if (!hasTouch) {
    v.erase(std::remove_if(v.begin(), v.end(),
                           [](const SettingInfo& s) {
                             return s.nameId == StrId::STR_TOUCH_READER_CONTROLS ||
                                    s.nameId == StrId::STR_WORD_SELECT_HOLD ||
                                    s.nameId == StrId::STR_WORD_HOLD_ACTION ||
                                    s.nameId == StrId::STR_TAP_TO_LOOK_UP ||
                                    s.nameId == StrId::STR_DISABLE_TOUCHSCREEN || s.nameId == StrId::STR_NEXT_PAGE ||
                                    s.nameId == StrId::STR_PREV_PAGE || s.nameId == StrId::STR_TAP_HIDE_STATUS_BAR ||
                                    s.nameId == StrId::STR_RTL_MIRROR_PAGE_TURNS ||
                                    s.nameId == StrId::STR_PINCH_FONT_RESIZE ||
                                    s.nameId == StrId::STR_TWO_FINGER_ROTATION ||
                                    s.nameId == StrId::STR_TWO_FINGER_SWIPE_UP ||
                                    s.nameId == StrId::STR_TWO_FINGER_SWIPE_DOWN ||
                                    s.nameId == StrId::STR_TWO_FINGER_SWIPE_LEFT ||
                                    s.nameId == StrId::STR_TWO_FINGER_SWIPE_RIGHT ||
                                    s.nameId == StrId::STR_LEFT_EDGE_UP || s.nameId == StrId::STR_LEFT_EDGE_DOWN ||
                                    s.nameId == StrId::STR_RIGHT_EDGE_UP || s.nameId == StrId::STR_RIGHT_EDGE_DOWN;
                           }),
            v.end());
  }
  if (!gpio.supportsMultiTouch()) {
    v.erase(std::remove_if(v.begin(), v.end(),
                           [](const SettingInfo& s) {
                             return s.nameId == StrId::STR_PINCH_FONT_RESIZE ||
                                    s.nameId == StrId::STR_TWO_FINGER_ROTATION ||
                                    s.nameId == StrId::STR_TWO_FINGER_SWIPE_UP ||
                                    s.nameId == StrId::STR_TWO_FINGER_SWIPE_DOWN ||
                                    s.nameId == StrId::STR_TWO_FINGER_SWIPE_LEFT ||
                                    s.nameId == StrId::STR_TWO_FINGER_SWIPE_RIGHT;
                           }),
            v.end());
  }
  for (auto& setting : v) {
    const bool isConfigurableSwipe =
        setting.nameId == StrId::STR_TWO_FINGER_SWIPE_UP || setting.nameId == StrId::STR_TWO_FINGER_SWIPE_DOWN ||
        setting.nameId == StrId::STR_TWO_FINGER_SWIPE_LEFT || setting.nameId == StrId::STR_TWO_FINGER_SWIPE_RIGHT ||
        setting.nameId == StrId::STR_LEFT_EDGE_UP || setting.nameId == StrId::STR_LEFT_EDGE_DOWN ||
        setting.nameId == StrId::STR_RIGHT_EDGE_UP || setting.nameId == StrId::STR_RIGHT_EDGE_DOWN;
    if (!isConfigurableSwipe) continue;
    if (!Frontlight.present()) {
      removeEnumRawValue(setting, CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_BRIGHTNESS);
      removeEnumRawValue(setting, CrossPointSettings::TWO_FINGER_SWIPE_DECREASE_BRIGHTNESS);
      removeEnumRawValue(setting, CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_WARMTH);
      removeEnumRawValue(setting, CrossPointSettings::TWO_FINGER_SWIPE_DECREASE_WARMTH);
    } else if (!Frontlight.hasColorTemperature()) {
      removeEnumRawValue(setting, CrossPointSettings::TWO_FINGER_SWIPE_INCREASE_WARMTH);
      removeEnumRawValue(setting, CrossPointSettings::TWO_FINGER_SWIPE_DECREASE_WARMTH);
    }
  }
  if (!UITheme::supportsCoverGrid()) {
    const auto themeIt =
        std::find_if(v.begin(), v.end(), [](const SettingInfo& s) { return s.nameId == StrId::STR_UI_THEME; });
    if (themeIt != v.end()) {
      removeEnumRawValue(*themeIt, static_cast<uint8_t>(CrossPointSettings::UI_THEME::COVER_GRID));
    }
  }
  if (hasTouch) {
    v.erase(std::remove_if(v.begin(), v.end(),
                           [](const SettingInfo& s) {
                             return s.nameId == StrId::STR_FRONT_BTN_FOLLOW_ORIENTATION ||
                                    s.nameId == StrId::STR_SUNLIGHT_FADING_FIX;
                           }),
            v.end());

    const auto themeIt =
        std::find_if(v.begin(), v.end(), [](const SettingInfo& s) { return s.nameId == StrId::STR_UI_THEME; });
    if (themeIt != v.end()) {
      removeEnumRawValue(*themeIt, static_cast<uint8_t>(CrossPointSettings::UI_THEME::CLASSIC));
      removeEnumRawValue(*themeIt, static_cast<uint8_t>(CrossPointSettings::UI_THEME::ROUNDEDRAFF));
    }
  }
  if (!gpio.hasHomeKey()) {
    v.erase(std::remove_if(v.begin(), v.end(),
                           [](const SettingInfo& s) {
                             return s.nameId == StrId::STR_IN_READER || s.nameId == StrId::STR_HOME_BUTTON_TAP ||
                                    s.nameId == StrId::STR_HOME_BUTTON_DOUBLE_TAP ||
                                    settingKeyIs(s, "homeButtonLongPressAction");
                           }),
            v.end());
    for (auto& setting : v) {
      if (settingKeyIs(setting, "shortPwrBtn") || settingKeyIs(setting, "longPwrBtn")) {
        removeEnumRawValue(setting, CrossPointSettings::TOGGLE_HOME_BUTTON_IN_READER);
      } else if (settingKeyIs(setting, "powerChordAction") || settingKeyIs(setting, "sideButtonChordAction")) {
        removeEnumRawValue(setting, shortcutRawValue(ShortcutOptionCatalog::ButtonChord,
                                                     CrossPointSettings::TOGGLE_HOME_BUTTON_IN_READER));
      }
    }
  }
  if (!Frontlight.present() || !gpio.hasTouch()) {
    for (auto& setting : v) {
      if (!settingKeyIs(setting, "shortPwrBtn") && !settingKeyIs(setting, "longPwrBtn") &&
          !settingKeyIs(setting, "powerChordAction") && !settingKeyIs(setting, "sideButtonChordAction")) {
        continue;
      }
      const auto catalog = settingKeyIs(setting, "powerChordAction") || settingKeyIs(setting, "sideButtonChordAction")
                               ? ShortcutOptionCatalog::ButtonChord
                               : ShortcutOptionCatalog::PowerButton;
      if (!Frontlight.present()) {
        removeEnumRawValue(setting, shortcutRawValue(catalog, CrossPointSettings::TOGGLE_FRONTLIGHT));
      }
      if (!gpio.hasTouch()) {
        removeEnumRawValue(setting, shortcutRawValue(catalog, CrossPointSettings::TOGGLE_TOUCHSCREEN));
      }
    }
  }
  if (!Frontlight.present()) {
    for (auto& setting : v) {
      if (setting.nameId == StrId::STR_REFRESH_FREQ) {
        removeEnumRawValue(setting, CrossPointSettings::REFRESH_NEVER);
      }
    }
  }
  if (registry && registry->getFamilyCount() > 0) {
    auto it = std::find_if(v.begin(), v.end(), [](const SettingInfo& s) { return s.nameId == StrId::STR_FONT_FAMILY; });
    if (it != v.end()) {
      *it = buildFontFamilySetting(registry);
    }
    auto fontSizeIt =
        std::find_if(v.begin(), v.end(), [](const SettingInfo& s) { return s.nameId == StrId::STR_FONT_SIZE; });
    if (fontSizeIt != v.end()) {
      *fontSizeIt = buildFontSizeSetting(registry);
    }
  }
  if (dictRegistry) {
    if (dictRegistry->count() > 0) {
      auto fontSizeIt =
          std::find_if(v.begin(), v.end(), [](const SettingInfo& s) { return s.nameId == StrId::STR_FONT_SIZE; });
      const size_t insertIndex =
          fontSizeIt == v.end() ? v.size() : static_cast<size_t>(std::distance(v.begin(), fontSizeIt) + 1);
      v.insert(v.begin() + insertIndex, buildDictionaryFontFamilySetting(registry));
      v.insert(v.begin() + insertIndex + 1, buildDictionaryFontSizeSetting(registry));
    }
    auto guideIt =
        std::find_if(v.begin(), v.end(), [](const SettingInfo& s) { return s.nameId == StrId::STR_GUIDE_READING; });
    // An index, not an iterator: each insert may move the vector.
    const size_t at = guideIt == v.end() ? v.size() : static_cast<size_t>(std::distance(v.begin(), guideIt) + 1);
    v.insert(v.begin() + at, buildDictionarySetting(dictRegistry));
  }
  return v;
}

inline void addSettingByName(std::vector<SettingInfo>& target, const std::vector<SettingInfo>& allSettings,
                             StrId nameId) {
  const auto it = std::find_if(allSettings.begin(), allSettings.end(),
                               [nameId](const auto& setting) { return setting.nameId == nameId; });
  if (it != allSettings.end()) {
    target.push_back(*it);
  }
}

inline void addSettingByKey(std::vector<SettingInfo>& target, const std::vector<SettingInfo>& allSettings,
                            const char* key);

inline bool hasSettingByName(const std::vector<SettingInfo>& allSettings, StrId nameId);

inline std::vector<SettingInfo> buildReaderSettingsParentList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> readerSettings;
  readerSettings.reserve(18);
  readerSettings.push_back(SettingInfo::Submenu(StrId::STR_READER_FONT_OPTIONS, SettingAction::ReaderFontOptions));
  readerSettings.push_back(SettingInfo::Submenu(StrId::STR_READER_PAGE_LAYOUT, SettingAction::ReaderPageLayout));
  readerSettings.push_back(SettingInfo::Action(StrId::STR_STATUS_BARS, SettingAction::CustomiseStatusBar));
  addSettingByName(readerSettings, allSettings, StrId::STR_PUBLISHER_PAGE_NUMBERS);
  addSettingByName(readerSettings, allSettings, StrId::STR_DISABLE_TOUCHSCREEN);
  addSettingByName(readerSettings, allSettings, StrId::STR_EMBEDDED_STYLE);
  addSettingByName(readerSettings, allSettings, StrId::STR_IMAGES);
  addSettingByName(readerSettings, allSettings, StrId::STR_FOCUS_READING);
  addSettingByName(readerSettings, allSettings, StrId::STR_GUIDE_READING);
  // One page for the offline and online dictionaries of each reading language.
  readerSettings.push_back(SettingInfo::Action(StrId::STR_DICTIONARIES, SettingAction::Dictionaries));
  readerSettings.push_back(SettingInfo::Action(StrId::STR_WORD_LIST_FILE, SettingAction::SaveWordList));
  addSettingByName(readerSettings, allSettings, StrId::STR_WORD_SELECT_HOLD);
  addSettingByName(readerSettings, allSettings, StrId::STR_WORD_HOLD_ACTION);
  addSettingByName(readerSettings, allSettings, StrId::STR_TAP_TO_LOOK_UP);
  addSettingByName(readerSettings, allSettings, StrId::STR_LOOK_IN_OTHER_DICTS);
  addSettingByName(readerSettings, allSettings, StrId::STR_FOOTNOTE_POPUP);

  addSettingByName(readerSettings, allSettings, StrId::STR_INDEXING_METHOD);
  return readerSettings;
}

inline std::vector<SettingInfo> buildBookReaderSettingsParentList(const std::vector<SettingInfo>& allSettings) {
  auto settings = buildReaderSettingsParentList(allSettings);
  settings.erase(
      std::remove_if(settings.begin(), settings.end(),
                     [](const SettingInfo& setting) { return setting.nameId == StrId::STR_DISABLE_TOUCHSCREEN; }),
      settings.end());
  return settings;
}

inline std::vector<SettingInfo> buildReaderFontSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(13);
  addSettingByName(settings, allSettings, StrId::STR_FONT_FAMILY);
  addSettingByName(settings, allSettings, StrId::STR_FONT_SIZE);
  addSettingByName(settings, allSettings, StrId::STR_DICTIONARY_FONT);
  addSettingByName(settings, allSettings, StrId::STR_DICTIONARY_FONT_SIZE);
  addSettingByName(settings, allSettings, StrId::STR_LINE_SPACING);
  addSettingByName(settings, allSettings, StrId::STR_WORD_SPACING);
  addSettingByName(settings, allSettings, StrId::STR_LETTER_SPACING);
  addSettingByName(settings, allSettings, StrId::STR_TEXT_AA);
#if (defined(FREEINK_DEVICE_X4PRO) && FREEINK_DEVICE_X4PRO) || \
    (defined(FREEINK_DEVICE_X4CLASSIC) && FREEINK_DEVICE_X4CLASSIC)
  addSettingByName(settings, allSettings, StrId::STR_SINGLE_REFRESH_TEXT);
#endif
  addSettingByName(settings, allSettings, StrId::STR_TEXT_DARKNESS);
  settings.push_back(SettingInfo::Action(StrId::STR_DOWNLOAD_FONTS, SettingAction::DownloadFonts));
  addSettingByName(settings, allSettings, StrId::STR_SD_FONT_SIZE_RANGE);
  return settings;
}

inline std::vector<SettingInfo> buildReaderPageLayoutSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(7);
  addSettingByName(settings, allSettings, StrId::STR_ORIENTATION);
  addSettingByName(settings, allSettings, StrId::STR_SCREEN_MARGIN);
  addSettingByName(settings, allSettings, StrId::STR_PARA_ALIGNMENT);
  addSettingByName(settings, allSettings, StrId::STR_HYPHENATION);
#if defined(CROSSINK_HYPHENATION_SD) && CROSSINK_HYPHENATION_SD
  settings.push_back(SettingInfo::Action(StrId::STR_HYPHENATION_MORE, SettingAction::HyphenationDownload));
#endif
  addSettingByName(settings, allSettings, StrId::STR_EXTRA_SPACING);
  addSettingByName(settings, allSettings, StrId::STR_FORCE_PARAGRAPH_INDENTS);
  return settings;
}

inline std::vector<SettingInfo> buildReaderScreenMarginSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(2);
  addSettingByName(settings, allSettings, StrId::STR_TOP_BOTTOM);
  addSettingByName(settings, allSettings, StrId::STR_LEFT_RIGHT);
  return settings;
}

inline void addSettingByKey(std::vector<SettingInfo>& target, const std::vector<SettingInfo>& allSettings,
                            const char* key) {
  const auto it = std::find_if(allSettings.begin(), allSettings.end(),
                               [key](const auto& setting) { return settingKeyIs(setting, key); });
  if (it != allSettings.end()) {
    target.push_back(*it);
  }
}

inline bool hasSettingByName(const std::vector<SettingInfo>& allSettings, StrId nameId) {
  return std::any_of(allSettings.begin(), allSettings.end(),
                     [nameId](const auto& setting) { return setting.nameId == nameId; });
}

inline bool hasSideButtonChordSetting(const std::vector<SettingInfo>& allSettings) {
  return deviceSupportsSideButtonChord(gpio) && hasSettingByName(allSettings, StrId::STR_SIDE_BUTTON_CHORD);
}

inline std::vector<SettingInfo> buildControlsSettingsParentList(const std::vector<SettingInfo>& allSettings) {
  const bool hasTiltPageTurnSetting = hasSettingByName(allSettings, StrId::STR_TILT_PAGE_TURN);
  const bool hasTiltPageTurnDirectionSetting = hasSettingByName(allSettings, StrId::STR_TILT_PAGE_TURN_DIRECTION);
  const bool hasTapsGestures = hasSettingByName(allSettings, StrId::STR_NEXT_PAGE);
  const bool hasFrontButtons = !gpio.hasTouch();
  const bool hasHomeKey = gpio.hasHomeKey();

  std::vector<SettingInfo> settings;
  settings.reserve(4 + (hasHomeKey ? 1u : 0u) + (hasFrontButtons ? 1u : 0u) + (hasTiltPageTurnSetting ? 1u : 0u) +
                   (hasTiltPageTurnDirectionSetting ? 1u : 0u) + (hasTapsGestures ? 1u : 0u));
  if (hasHomeKey) {
    settings.push_back(SettingInfo::Submenu(StrId::STR_HOME_BUTTON, SettingAction::ControlsHomeButton));
  }
  settings.push_back(SettingInfo::Submenu(StrId::STR_POWER_BUTTON, SettingAction::ControlsPowerButton));
  if (hasFrontButtons) {
    settings.push_back(SettingInfo::Submenu(StrId::STR_FRONT_BUTTONS, SettingAction::ControlsFrontButtons));
  }
  settings.push_back(SettingInfo::Submenu(StrId::STR_SIDE_BUTTONS, SettingAction::ControlsSideButtons));
  settings.push_back(SettingInfo::Action(StrId::STR_QUICK_ACTIONS, SettingAction::QuickActions));
  if (Frontlight.present() && gpio.hasTouch()) {
    settings.push_back(SettingInfo::Submenu(StrId::STR_CC_CONTROL_CENTER, SettingAction::ControlsControlCenter));
  }
  if (hasTapsGestures) {
    settings.push_back(SettingInfo::Submenu(StrId::STR_TAPS_AND_GESTURES, SettingAction::ControlsTapsGestures));
  }
  if (hasTiltPageTurnSetting) addSettingByName(settings, allSettings, StrId::STR_TILT_PAGE_TURN);
  if (hasTiltPageTurnDirectionSetting) addSettingByName(settings, allSettings, StrId::STR_TILT_PAGE_TURN_DIRECTION);
  return settings;
}

inline std::vector<SettingInfo> buildControlsControlCenterSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(CrossPointSettings::CONTROL_CENTER_SLOTS);
  for (const char* key : {"ccSlot1", "ccSlot2", "ccSlot3", "ccSlot4", "ccSlot5", "ccSlot6", "ccSlot7", "ccSlot8"}) {
    addSettingByKey(settings, allSettings, key);
  }
  return settings;
}

// touchLock adds "Turn off touch": Settings only, not the menu inside a book.
inline std::vector<SettingInfo> buildControlsTapsGesturesSettingsList(const std::vector<SettingInfo>& allSettings,
                                                                      const bool touchLock = false) {
  std::vector<SettingInfo> settings;
  settings.reserve(18);
  addSettingByName(settings, allSettings, StrId::STR_NEXT_PAGE);
  addSettingByName(settings, allSettings, StrId::STR_PREV_PAGE);
  addSettingByName(settings, allSettings, StrId::STR_RTL_MIRROR_PAGE_TURNS);
  addSettingByName(settings, allSettings, StrId::STR_PINCH_FONT_RESIZE);
  addSettingByName(settings, allSettings, StrId::STR_TWO_FINGER_ROTATION);
  addSettingByName(settings, allSettings, StrId::STR_TAP_HIDE_STATUS_BAR);
  if (touchLock) addSettingByName(settings, allSettings, StrId::STR_DISABLE_TOUCHSCREEN);
  if (hasSettingByName(allSettings, StrId::STR_TWO_FINGER_SWIPE_UP)) {
    settings.push_back(SettingInfo::SectionHeader(StrId::STR_TWO_FINGER_SWIPE));
    for (const StrId id : {StrId::STR_TWO_FINGER_SWIPE_UP, StrId::STR_TWO_FINGER_SWIPE_DOWN,
                           StrId::STR_TWO_FINGER_SWIPE_LEFT, StrId::STR_TWO_FINGER_SWIPE_RIGHT}) {
      addSettingByName(settings, allSettings, id);
    }
  }
  if (hasSettingByName(allSettings, StrId::STR_LEFT_EDGE_UP)) {
    settings.push_back(SettingInfo::SectionHeader(StrId::STR_LEFT_EDGE));
    addSettingByName(settings, allSettings, StrId::STR_LEFT_EDGE_UP);
    addSettingByName(settings, allSettings, StrId::STR_LEFT_EDGE_DOWN);
    settings.push_back(SettingInfo::SectionHeader(StrId::STR_RIGHT_EDGE));
    addSettingByName(settings, allSettings, StrId::STR_RIGHT_EDGE_UP);
    addSettingByName(settings, allSettings, StrId::STR_RIGHT_EDGE_DOWN);
  }
  return settings;
}

inline std::vector<SettingInfo> buildControlsHomeButtonSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(4);
  addSettingByName(settings, allSettings, StrId::STR_IN_READER);
  addSettingByName(settings, allSettings, StrId::STR_HOME_BUTTON_TAP);
  addSettingByName(settings, allSettings, StrId::STR_HOME_BUTTON_DOUBLE_TAP);
  addSettingByKey(settings, allSettings, "homeButtonLongPressAction");
  return settings;
}

inline std::vector<SettingInfo> buildControlsPowerSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(4);
  addSettingByKey(settings, allSettings, "shortPwrBtn");
  addSettingByKey(settings, allSettings, "longPwrBtn");
  if (SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::FOOTNOTES ||
      SETTINGS.longPwrBtn == CrossPointSettings::SHORT_PWRBTN::FOOTNOTES ||
      SETTINGS.longPressMenuAction == CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_FOOTNOTES ||
      SETTINGS.longPressBackAction == CrossPointSettings::LONG_PRESS_MENU_ACTION::LONG_MENU_FOOTNOTES) {
    addSettingByName(settings, allSettings, StrId::STR_PWR_BTN_FOOTNOTE_BACK);
  }
  addSettingByName(settings, allSettings, StrId::STR_POWER_BUTTON_CHORD);
  return settings;
}

inline std::vector<SettingInfo> buildControlsFrontButtonSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(5);
  settings.push_back(SettingInfo::Action(StrId::STR_REMAP_FRONT_BUTTONS, SettingAction::RemapFrontButtons));
  settings.push_back(
      SettingInfo::Action(StrId::STR_REMAP_FRONT_BUTTONS_READER, SettingAction::RemapFrontButtonsReader));
  addSettingByKey(settings, allSettings, "longPressButtonBehavior");
  addSettingByName(settings, allSettings, StrId::STR_LONG_PRESS_BACK_ACTION);
  addSettingByName(settings, allSettings, StrId::STR_LONG_PRESS_MENU_ACTION);
  return settings;
}

inline std::vector<SettingInfo> buildControlsSideButtonSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  const bool hasChord = hasSideButtonChordSetting(allSettings);
  settings.reserve(7 + (hasChord ? 1u : 0u));
  if (hasChord) {
    addSettingByName(settings, allSettings, StrId::STR_SIDE_BUTTON_CHORD);
  }
  settings.push_back(SettingInfo::SectionHeader(StrId::STR_DIR_LEFT));
  addSettingByKey(settings, allSettings, "sideButtonUpShort");
  addSettingByKey(settings, allSettings, "sideButtonUpLong");
  settings.push_back(SettingInfo::SectionHeader(StrId::STR_DIR_RIGHT));
  addSettingByKey(settings, allSettings, "sideButtonDownShort");
  addSettingByKey(settings, allSettings, "sideButtonDownLong");
  return settings;
}

inline std::vector<SettingInfo> buildDisplayFrontlightSettingsList(const std::vector<SettingInfo>& allSettings);

// Settings > Screen & Light: one page with titles.
inline std::vector<SettingInfo> buildGroupedDisplaySettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(20);
  settings.push_back(SettingInfo::SectionHeader(StrId::STR_SEC_LOOK));
  addSettingByName(settings, allSettings, StrId::STR_UI_THEME);
  settings.push_back(SettingInfo::Submenu(StrId::STR_DESK_TILES, SettingAction::DisplayDeskTiles));
  addSettingByName(settings, allSettings, StrId::STR_NIGHT_MODE);
  addSettingByName(settings, allSettings, StrId::STR_UI_SCALE);
  if (gpio.hasTouch()) addSettingByName(settings, allSettings, StrId::STR_ROW_HEIGHT);
  settings.push_back(SettingInfo::SectionHeader(StrId::STR_SEC_SCREEN));
  addSettingByName(settings, allSettings, StrId::STR_REFRESH_FREQ);
  addSettingByName(settings, allSettings, StrId::STR_HIDE_BATTERY);
  addSettingByName(settings, allSettings, StrId::STR_SUNLIGHT_FADING_FIX);
  addSettingByName(settings, allSettings, StrId::STR_FAST_SCREEN_LINK);
  if (Frontlight.present()) {
    settings.push_back(SettingInfo::SectionHeader(StrId::STR_FRONTLIGHT));
    for (auto& setting : buildDisplayFrontlightSettingsList(allSettings)) settings.push_back(std::move(setting));
  }
  return settings;
}

inline std::vector<SettingInfo> buildDisplayDeskTilesSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(CrossPointSettings::DESK_TILE_SLOTS);
  for (const char* key : {"deskTile1", "deskTile2", "deskTile3", "deskTile4", "deskTile5", "deskTile6"}) {
    addSettingByKey(settings, allSettings, key);
  }
  return settings;
}

inline std::vector<SettingInfo> buildDisplayFrontlightSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(7);

  // First match by name: the night light's category-less state entry shares
  // STR_NIGHT_LIGHT but is added after the Display toggle.
  auto addDisplaySetting = [&](const StrId nameId) {
    const auto it = std::find_if(allSettings.begin(), allSettings.end(),
                                 [nameId](const auto& setting) { return setting.nameId == nameId; });
    if (it != allSettings.end()) settings.push_back(*it);
  };

  addDisplaySetting(StrId::STR_RESTORE_LIGHT_ON_WAKE);
  if (halClock.isAvailable()) {
    addDisplaySetting(StrId::STR_FRONTLIGHT_SCHEDULE);
    addDisplaySetting(StrId::STR_START);
    addDisplaySetting(StrId::STR_END);
    addDisplaySetting(StrId::STR_NIGHT_LIGHT);
    addDisplaySetting(StrId::STR_NIGHT_FROM);
    addDisplaySetting(StrId::STR_NIGHT_UNTIL);
  }
  return settings;
}

// Settings > Sleep.
inline std::vector<SettingInfo> buildDisplaySleepSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> sleepSettings;
  sleepSettings.reserve(6);

  auto addSleepSetting = [&](StrId nameId, StrId displayNameId) {
    const auto it = std::find_if(allSettings.begin(), allSettings.end(),
                                 [nameId](const auto& setting) { return setting.nameId == nameId; });
    if (it != allSettings.end()) {
      sleepSettings.push_back(*it);
      sleepSettings.back().nameId = displayNameId;
    }
  };

  addSleepSetting(StrId::STR_TIME_TO_SLEEP, StrId::STR_TIME_TO_SLEEP);
  addSleepSetting(StrId::STR_SLEEP_SCREEN, StrId::STR_SLEEP_SCREEN_WALLPAPER);
  addSleepSetting(StrId::STR_SLEEP_COVER_MODE, StrId::STR_SLEEP_COVER_MODE_SHORT);
  addSleepSetting(StrId::STR_SLEEP_COVER_FILTER, StrId::STR_SLEEP_COVER_FILTER_SHORT);
  addSleepSetting(StrId::STR_QUICK_RESUME_TIMEOUT, StrId::STR_QUICK_RESUME_TIMEOUT);
  addSleepSetting(StrId::STR_CUSTOM_BOOTSCREEN, StrId::STR_CUSTOM_BOOTSCREEN);

  return sleepSettings;
}

// "Show Clock" is one choice made of two things: the clock in the header outside books, and a
// clock place in the book's status bar.
inline SettingInfo buildShowClockSetting() {
  return SettingInfo::DynamicEnum(
      StrId::STR_SHOW_CLOCK,
      {StrId::STR_SHOWN_EVERYWHERE, StrId::STR_SHOWN_IN_BOOKS, StrId::STR_SHOWN_OUTSIDE_BOOKS, StrId::STR_NEVER},
      []() -> uint8_t {
        const bool books = SETTINGS.shouldShowClockInReader();
        const bool outside = SETTINGS.shouldShowClockOutsideReader();
        return books ? (outside ? 0 : 1) : (outside ? 2 : 3);
      },
      [](const uint8_t choice) {
        SETTINGS.showClockOutsideReader = choice == 0 || choice == 2;
        const bool books = choice < 2;
        if (books == SETTINGS.shouldShowClockInReader()) return;
        if (!books) {
          for (auto* bar : {&SETTINGS.topReaderStatusBar, &SETTINGS.bottomReaderStatusBar}) {
            std::replace(bar->slots.begin(), bar->slots.end(), ReaderStatusBarItem::Clock, ReaderStatusBarItem::Empty);
          }
          return;
        }
        auto& slots = SETTINGS.topReaderStatusBar.slots;
        auto at = slots.begin() + ReaderStatusBarConfig::CENTER;
        if (*at != ReaderStatusBarItem::Empty) at = std::find(slots.begin(), slots.end(), ReaderStatusBarItem::Empty);
        if (at == slots.end()) at = slots.begin() + ReaderStatusBarConfig::CENTER;
        *at = ReaderStatusBarItem::Clock;
      });
}

// Settings > Date & Time. The calendar applies everywhere a date shows.
inline std::vector<SettingInfo> buildDateTimeSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(11);
  addSettingByName(settings, allSettings, StrId::STR_CALENDAR);
  addSettingByName(settings, allSettings, StrId::STR_DATE_FORMAT);
  addSettingByName(settings, allSettings, StrId::STR_DATE_SEPARATOR);
  if (halClock.isAvailable()) {
    addSettingByName(settings, allSettings, StrId::STR_CLOCK_FORMAT);
    settings.push_back(buildShowClockSetting());
    addSettingByName(settings, allSettings, StrId::STR_LIVE_CLOCK);
    addSettingByName(settings, allSettings, StrId::STR_CLOCK_AUTO_ZONE);
    addSettingByName(settings, allSettings, StrId::STR_CLOCK_UTC_OFFSET);
    addSettingByName(settings, allSettings, StrId::STR_CLOCK_DST);
    settings.push_back(SettingInfo::Action(StrId::STR_CLOCK_SYNC_NOW, SettingAction::ClockSync));
  }
  return settings;
}

// Settings > Reading: text, page and book.
inline std::vector<SettingInfo> buildReadingSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(22);
  settings.push_back(SettingInfo::Action(StrId::STR_FONT_AND_SIZE, SettingAction::ReaderFontOptions));
  settings.push_back(SettingInfo::Submenu(StrId::STR_READER_PAGE_LAYOUT, SettingAction::ReaderPageLayout));
  settings.push_back(SettingInfo::Action(StrId::STR_STATUS_BARS, SettingAction::CustomiseStatusBar));
  settings.push_back(SettingInfo::SectionHeader(StrId::STR_SEC_TEXT));
  for (const StrId id : {StrId::STR_DICTIONARY_FONT, StrId::STR_DICTIONARY_FONT_SIZE, StrId::STR_WORD_SPACING,
                         StrId::STR_LETTER_SPACING, StrId::STR_TEXT_AA, StrId::STR_SINGLE_REFRESH_TEXT,
                         StrId::STR_TEXT_DARKNESS, StrId::STR_SD_FONT_SIZE_RANGE}) {
    addSettingByName(settings, allSettings, id);
  }
  settings.push_back(SettingInfo::SectionHeader(StrId::STR_SEC_BOOK));
  for (const StrId id : {StrId::STR_PUBLISHER_PAGE_NUMBERS, StrId::STR_EMBEDDED_STYLE, StrId::STR_IMAGES,
                         StrId::STR_FOCUS_READING, StrId::STR_GUIDE_READING, StrId::STR_FOOTNOTE_POPUP,
                         StrId::STR_INDEXING_METHOD}) {
    addSettingByName(settings, allSettings, id);
  }
  return settings;
}

// Settings > Reading > Page Layout, with the margins on the same page.
inline std::vector<SettingInfo> buildSettingsPageLayoutList(const std::vector<SettingInfo>& allSettings) {
  auto settings = buildReaderPageLayoutSettingsList(allSettings);
  settings.erase(std::remove_if(settings.begin(), settings.end(),
                                [](const SettingInfo& s) { return s.action == SettingAction::ScreenMargin; }),
                 settings.end());
  settings.push_back(SettingInfo::SectionHeader(StrId::STR_SCREEN_MARGIN));
  addSettingByName(settings, allSettings, StrId::STR_TOP_BOTTOM);
  addSettingByName(settings, allSettings, StrId::STR_LEFT_RIGHT);
  return settings;
}

// Settings > Language & Dictionaries.
inline std::vector<SettingInfo> buildLanguageSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(10);
  settings.push_back(SettingInfo::Action(StrId::STR_LANGUAGE, SettingAction::Language));
  settings.push_back(SettingInfo::Action(StrId::STR_KEYBOARD_LAYOUTS, SettingAction::KeyboardLayouts));
  settings.push_back(SettingInfo::Action(StrId::STR_DICTIONARIES, SettingAction::Dictionaries));
  for (const StrId id : {StrId::STR_TAP_TO_LOOK_UP, StrId::STR_WORD_HOLD_ACTION, StrId::STR_WORD_SELECT_HOLD,
                         StrId::STR_LOOK_IN_OTHER_DICTS, StrId::STR_ONLINE_WIFI_ALWAYS}) {
    addSettingByName(settings, allSettings, id);
  }
  settings.push_back(SettingInfo::Action(StrId::STR_WORD_LIST_FILE, SettingAction::SaveWordList));
  return settings;
}

// Network group: connections and online services.
inline std::vector<SettingInfo> buildNetworkSettingsList() {
  return {SettingInfo::Action(StrId::STR_WIFI_NETWORKS, SettingAction::Network),
          SettingInfo::Action(StrId::STR_BT_PAGE_TURNER, SettingAction::BluetoothPageTurner),
          SettingInfo::Action(StrId::STR_KOREADER_SYNC, SettingAction::KOReaderSync),
          SettingInfo::Action(StrId::STR_OPDS_SERVERS, SettingAction::OPDSBrowser)};
}

// Settings > Device.
inline std::vector<SettingInfo> buildGeneralSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(4);
  addSettingByName(settings, allSettings, StrId::STR_DEVICE_NAME);
  settings.push_back(SettingInfo::Action(StrId::STR_CHECK_UPDATES, SettingAction::CheckForUpdates));
  settings.push_back(SettingInfo::Action(StrId::STR_SD_FIRMWARE_UPDATE, SettingAction::SdFirmwareUpdate));
  settings.push_back(SettingInfo::Action(StrId::STR_CLEAR_READING_CACHE, SettingAction::ClearCache));
  return settings;
}

// Settings > Library.
inline std::vector<SettingInfo> buildSystemFilesCacheSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(7);
  addSettingByName(settings, allSettings, StrId::STR_SHOW_HIDDEN_FILES);
  addSettingByName(settings, allSettings, StrId::STR_HIDE_FILE_EXTENSION);
  addSettingByName(settings, allSettings, StrId::STR_FILE_BROWSER_DISPLAY);
  addSettingByName(settings, allSettings, StrId::STR_LIBRARY_USE_METADATA);
  addSettingByName(settings, allSettings, StrId::STR_REMOVE_READ_FROM_RECENTS);
  addSettingByName(settings, allSettings, StrId::STR_MOVE_FINISHED_TO_READ);
  settings.push_back(SettingInfo::Submenu(StrId::STR_READING_STATS, SettingAction::SystemGlobalStats));
  return settings;
}

inline std::vector<SettingInfo> buildFileBrowserSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(3);
  addSettingByName(settings, allSettings, StrId::STR_SHOW_HIDDEN_FILES);
  addSettingByName(settings, allSettings, StrId::STR_HIDE_FILE_EXTENSION);
  addSettingByName(settings, allSettings, StrId::STR_FILE_BROWSER_DISPLAY);
  return settings;
}

// Settings > Library > Reading Stats.
inline std::vector<SettingInfo> buildSystemReadingStatsSettingsList(const std::vector<SettingInfo>& allSettings) {
  std::vector<SettingInfo> settings;
  settings.reserve(6);
  addSettingByName(settings, allSettings, StrId::STR_TRACK_READING_STATS);
  if (!SETTINGS.shouldTrackReadingStats()) return settings;
  addSettingByName(settings, allSettings, StrId::STR_IDLE_TIME_THRESHOLD);
  settings.push_back(SettingInfo::SectionHeader(StrId::STR_ALL_TIME_STATS));
  if (halClock.isAvailable()) {
    addSettingByName(settings, allSettings, StrId::STR_AUTO_BACKUP_STATS);
  }
  settings.push_back(SettingInfo::Action(StrId::STR_BACKUP_NOW, SettingAction::BackupStats));
  settings.push_back(SettingInfo::Action(StrId::STR_RESET_ALL_TIME_STATS, SettingAction::ResetGlobalStats));
  return settings;
}
