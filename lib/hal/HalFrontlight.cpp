#include "HalFrontlight.h"

#include <Logging.h>
#ifndef SIMULATOR
#include <esp_timer.h>
#endif

namespace {
constexpr int FADE_STEPS = 15;
constexpr uint64_t FADE_STEP_US = 30000;
}  // namespace

HalFrontlight HalFrontlight::instance;

void HalFrontlight::begin(const uint8_t brightness, const uint8_t warmth, const bool on) {
  if (!manager.present()) {
    return;
  }
  manager.begin();
  lastBrightness = brightness > 100 ? 100 : brightness;
  manager.setColorTemperature(warmth > 100 ? 100 : warmth);
  lit = on;
  manager.setBrightness(lit ? lastBrightness : 0);
  LOG_INF("LIGHT", "Frontlight up: %u%% warm=%u%% %s", lastBrightness, manager.colorTemperature(), lit ? "on" : "off");
}

void HalFrontlight::setBrightness(const uint8_t percent) {
  lastBrightness = percent > 100 ? 100 : percent;
  if (lit) {
    stopFade();
    manager.setBrightness(lastBrightness);
  }
}

void HalFrontlight::setWarmth(const uint8_t warmPercent) {
  manager.setColorTemperature(warmPercent > 100 ? 100 : warmPercent);
}

void HalFrontlight::setOn(const bool on) {
  // A running fade is cut short even if it already ends where we want (deep sleep).
  if (on == lit && fadeStep < 0) {
    return;
  }
  stopFade();
  lit = on;
  manager.setBrightness(lit ? lastBrightness : 0);
}

void HalFrontlight::stopFade() {
  fadeStep = -1;
#ifndef SIMULATOR
  if (fadeTimer) esp_timer_stop(static_cast<esp_timer_handle_t>(fadeTimer));
#endif
}

void HalFrontlight::fadeTick(void* self) {
  auto* light = static_cast<HalFrontlight*>(self);
  const int step = light->fadeStep + 1;
  if (step <= 0) return;  // stopped meanwhile
  // Squared: the eye sees small levels far apart, so most steps are spent down there.
  const int k = light->lit ? step : FADE_STEPS - step;
  int level = light->lastBrightness * k * k / (FADE_STEPS * FADE_STEPS);
  if (level == 0 && k > 0 && light->lastBrightness > 0) level = 1;
  light->manager.setBrightness(static_cast<uint8_t>(level));
  if (step >= FADE_STEPS) {
    light->stopFade();
  } else {
    light->fadeStep = step;
  }
}

void HalFrontlight::fadeOn(const bool on) {
  if (on == lit || !manager.present()) {
    setOn(on);
    return;
  }
  stopFade();
  lit = on;
#ifndef SIMULATOR
  if (!fadeTimer) {
    esp_timer_create_args_t args = {};
    args.callback = &HalFrontlight::fadeTick;
    args.arg = this;
    args.name = "light-fade";
    esp_timer_handle_t handle = nullptr;
    if (esp_timer_create(&args, &handle) == ESP_OK) fadeTimer = handle;
  }
  fadeStep = 0;
  if (fadeTimer && esp_timer_start_periodic(static_cast<esp_timer_handle_t>(fadeTimer), FADE_STEP_US) == ESP_OK) return;
  fadeStep = -1;
#endif
  manager.setBrightness(lit ? lastBrightness : 0);
}

