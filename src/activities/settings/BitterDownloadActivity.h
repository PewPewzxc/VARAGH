#pragma once

#include "activities/Activity.h"
#include "activities/ScreenTransitionRefresh.h"

// VARAGH: downloads the Bitter reading font (four TTF faces, 0.6 MB) over Wi-Fi when it is chosen in
// Font Family on a reader whose firmware leaves it out. The files sit in one release shared by every
// version (card-files-1), so a new firmware needs no new upload. The caller checks the card for Bitter
// afterwards; this screen closes by itself once all four faces are there.
class BitterDownloadActivity final : public Activity {
 public:
  BitterDownloadActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("BitterDownload", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool skipLoopDelay() override { return true; }
  void render(RenderLock&&) override;

 private:
  enum State { DOWNLOADING, FAILED };
  State state = DOWNLOADING;
  uint8_t filesDone = 0;
  bool started = false;
  bool shouldTearDownWifiOnExit = false;
  ScreenTransitionRefresh screenTransitionRefresh;

  void download();
};
