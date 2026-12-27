#pragma once

#include <atomic>
#include <functional>
#include <string>

#include "MappedInputManager.h"
#include "activities/Activity.h"

class BmpViewerActivity final : public Activity {
 public:
  BmpViewerActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string filePath);

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  void onFrontlightPanelClosed() override { requestImageRedraw(); }

 private:
  void requestImageRedraw();
  void drawImage();
  void loadSiblingImages();
  void drawPngImage();
  void doSetSleepCover();
  void showContextMenu();
  void promptDeleteImage();
  void pinSleepFavorite();
  void unpinSleepFavorite();
  void pinBootFavorite();
  void unpinBootFavorite();

  std::string filePath;
  std::vector<std::string> siblingImages;
  int currentImageIndex = -1;
  // On entry, for another image, and after a menu or panel drew over it. Other updates (battery, USB)
  // must not decode the image again.
  std::atomic<bool> needsImageRedraw{true};
};
