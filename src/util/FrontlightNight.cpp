#include "FrontlightNight.h"

#include <Arduino.h>
#include <CrossInkHalFrontlight.h>
#include <HalClock.h>

#include <utility>

#include "CrossPointSettings.h"
#include "util/LocalClockOffset.h"

namespace {

// -1 = not read yet. Remembered so tick() acts only when the schedule's
// answer changes, never against a switch made by hand in between.
int8_t lastWanted = -1;
int8_t lastWantedDark = -1;

bool scheduleWants(bool& night, bool& dark) {
  uint8_t hour = 0;
  uint8_t minute = 0;
  if (!halClock.getTime(hour, minute)) return false;
  const uint16_t now = FrontlightSchedule::localTimeOfDay(hour, minute, localClockOffsetQ());
  night = FrontlightNight::scheduleWantsNight(SETTINGS.frontlightNightEnabled != 0, SETTINGS.frontlightNightStart,
                                              SETTINGS.frontlightNightEnd, now);
  dark = FrontlightNight::scheduleWantsNight(SETTINGS.screenDarkAtNight != 0, SETTINGS.frontlightNightStart,
                                             SETTINGS.frontlightNightEnd, now);
  return true;
}

void swapSets(const bool night) {
  std::swap(SETTINGS.frontlightBrightness, SETTINGS.frontlightOtherBrightness);
  std::swap(SETTINGS.frontlightWarmth, SETTINGS.frontlightOtherWarmth);
  SETTINGS.frontlightLiveIsNight = night ? 1 : 0;
}

bool followDark(const bool dark) {
  const bool unused = SETTINGS.screenDarkAtNight == 0 && lastWantedDark <= 0;
  if (unused || lastWantedDark == static_cast<int8_t>(dark)) return false;
  lastWantedDark = dark ? 1 : 0;
  const bool changed = (SETTINGS.screenInverted != 0) != dark;
  SETTINGS.screenInverted = dark ? 1 : 0;
  return changed;
}

}  // namespace

namespace FrontlightNight {

bool isNight() { return SETTINGS.frontlightLiveIsNight != 0; }

bool setNight(const bool night) {
  if (isNight() == night) return false;
  // While the light runs, the driver holds the newest values of the live set.
  if (Frontlight.present()) {
    SETTINGS.frontlightBrightness = Frontlight.brightness();
    SETTINGS.frontlightWarmth = Frontlight.warmth();
  }
  swapSets(night);
  Frontlight.setBrightness(SETTINGS.frontlightBrightness);
  Frontlight.setWarmth(SETTINGS.frontlightWarmth);
  return true;
}

void applyAtBoot() {
  bool night = false;
  bool dark = false;
  if (!scheduleWants(night, dark)) return;
  followDark(dark);
  lastWanted = night ? 1 : 0;
  // Night light switched off in Settings: back to the day set for good.
  if (SETTINGS.frontlightNightEnabled == 0) night = false;
  if (isNight() != night) swapSets(night);
}

bool tick() {
  static uint32_t lastCheckMs = 0;
  static uint8_t lastDarkSetting = 0;
  if (SETTINGS.frontlightNightEnabled == 0 && !isNight() && SETTINGS.screenDarkAtNight == 0 && lastDarkSetting == 0) {
    return false;
  }
  // The clock chip is read once a minute at most; the dark mode switch answers at once.
  if (lastCheckMs != 0 && millis() - lastCheckMs < 60000 && lastDarkSetting == SETTINGS.screenDarkAtNight) return false;
  lastCheckMs = millis() | 1;
  lastDarkSetting = SETTINGS.screenDarkAtNight;
  bool night = false;
  bool dark = false;
  if (!scheduleWants(night, dark)) return false;
  const bool darkChanged = followDark(dark);
  const int8_t wanted = night ? 1 : 0;
  if (wanted == lastWanted) return darkChanged;
  lastWanted = wanted;
  return setNight(night) || darkChanged;
}

}  // namespace FrontlightNight
