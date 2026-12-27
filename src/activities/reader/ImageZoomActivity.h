#pragma once

#include <Epub/blocks/ImageBlock.h>

#include "activities/Activity.h"
#include "ImageZoomGeometry.h"

// One picture of the book at 2x to 4x of the screen. Buttons or swipes move it, Confirm or a tap enlarges it.
// The visible part is decoded straight to the screen, so it needs no more memory than the page itself.
class ImageZoomActivity final : public Activity {
 public:
  ImageZoomActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, const ImageBlock& image)
      : Activity("ImageZoom", renderer, mappedInput),
        imagePath(image.getImagePath()),
        sourcePath(image.getSourcePath()),
        pageSize{image.getWidth(), image.getHeight()} {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isReaderActivity() const override { return true; }
  bool allowPowerAsConfirmInReaderMode() const override { return true; }

 private:
  static constexpr int MIN_ZOOM = 2;
  static constexpr int MAX_ZOOM = 4;

  void setZoom(int next, int atX, int atY);
  void move(int dx, int dy);

  const std::string imagePath;
  const std::string sourcePath;
  const ImageZoomGeometry::Size pageSize;
  ImageZoomGeometry::Size size;
  int zoom = MIN_ZOOM;
  bool drawGray = true;
  int x = 0;
  int y = 0;
};
