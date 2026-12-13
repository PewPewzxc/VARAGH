#pragma once

#include "activities/Activity.h"
#include "activities/ScreenTransitionRefresh.h"

// VARAGH: downloads files the firmware leaves out, over Wi-Fi: the Bitter reading font (four TTF faces,
// 0.6 MB, when it is chosen in Font Family) or the six larger hyphenation tables (0.1 MB). The files sit
// in one release shared by every version (card-files-1), so a new firmware needs no new upload. The Bitter
// caller checks the card afterwards; that screen closes by itself once all four faces are there.
class CardFilesDownloadActivity final : public Activity {
 public:
  enum class Kind : uint8_t { Bitter, Hyphenation };

  CardFilesDownloadActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const Kind kind)
      : Activity("CardFilesDownload", renderer, mappedInput), kind(kind) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  bool skipLoopDelay() override { return true; }
  void render(RenderLock&&) override;

 private:
  enum State { DOWNLOADING, FAILED, DONE };
  const Kind kind;
  State state = DOWNLOADING;
  uint8_t filesDone = 0;
  bool started = false;
  bool shouldTearDownWifiOnExit = false;
  ScreenTransitionRefresh screenTransitionRefresh;

  void download();
};
