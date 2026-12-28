#include "ImageZoomActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <cstdio>

#include "MappedInputManager.h"
#include "ReaderUtils.h"
#include "components/UITheme.h"
#include "fontIds.h"

namespace {
constexpr int BACK_BOX_WIDTH = 96;
constexpr int BACK_BOX_HEIGHT = 56;
}  // namespace

void ImageZoomActivity::onEnter() {
  Activity::onEnter();
  mappedInput.setReaderTouchscreenOverride(true);
  setZoom(MIN_ZOOM, 0, 0);
}

void ImageZoomActivity::onExit() {
  // A zoom that ran out of memory must not hide the picture on the page.
  ImageBlock::clearSessionRenderFailures();
  mappedInput.setReaderTouchscreenOverride(false);
  Activity::onExit();
}

void ImageZoomActivity::setZoom(const int next, const int atX, const int atY) {
  {
    RenderLock lock(*this);
    const int screenWidth = renderer.getScreenWidth();
    const int screenHeight = renderer.getScreenHeight();
    const auto fitted = ImageZoomGeometry::fit(pageSize, {screenWidth, screenHeight});
    const ImageZoomGeometry::Size old = size;
    zoom = next;
    size = {fitted.width * zoom, fitted.height * zoom};
    x = ImageZoomGeometry::zoomOrigin(x, old.width, size.width, screenWidth, atX);
    y = ImageZoomGeometry::zoomOrigin(y, old.height, size.height, screenHeight, atY);
  }
  requestUpdate();
}

void ImageZoomActivity::move(const int dx, const int dy) {
  {
    RenderLock lock(*this);
    const int newX = ImageZoomGeometry::clampOrigin(x + dx, size.width, renderer.getScreenWidth());
    const int newY = ImageZoomGeometry::clampOrigin(y + dy, size.height, renderer.getScreenHeight());
    if (newX == x && newY == y) return;
    x = newX;
    y = newY;
  }
  requestUpdate();
}

void ImageZoomActivity::loop() {
  using Button = MappedInputManager::Button;
  const int screenWidth = renderer.getScreenWidth();
  const int screenHeight = renderer.getScreenHeight();

  if (mappedInput.wasReleased(Button::Back) || mappedInput.wasHomeGesture() ||
      mappedInput.wasTapInRect(0, 0, BACK_BOX_WIDTH, BACK_BOX_HEIGHT)) {
    finish();
    return;
  }

  int tapX = screenWidth / 2;
  int tapY = screenHeight / 2;
  if (mappedInput.wasReleased(Button::Confirm) || mappedInput.wasScreenTapped(tapX, tapY)) {
    setZoom(zoom < MAX_ZOOM ? zoom + 1 : MIN_ZOOM, tapX, tapY);
    return;
  }

  MappedInputManager::SwipeDir direction;
  int startX, startY, endX, endY;
  if (mappedInput.wasSwipeWithPoints(direction, startX, startY, endX, endY)) {
    // The picture follows the finger, further than the finger went: each step is a new decode.
    move((endX - startX) * 3 / 2, (endY - startY) * 3 / 2);
    return;
  }

  const int stepX = screenWidth * 2 / 3;
  const int stepY = screenHeight * 2 / 3;
  if (mappedInput.wasReleased(Button::Left)) move(stepX, 0);
  if (mappedInput.wasReleased(Button::Right)) move(-stepX, 0);
  if (mappedInput.wasReleased(Button::Up)) move(0, stepY);
  if (mappedInput.wasReleased(Button::Down)) move(0, -stepY);
}

void ImageZoomActivity::render(RenderLock&&) {
  const bool foreground = ReaderUtils::readerForegroundBlack();
  ImageBlock picture(imagePath, sourcePath, static_cast<int16_t>(size.width), static_cast<int16_t>(size.height));
  // The labels lie over the picture; `white` empties their place, also in the two gray planes.
  const auto drawPicture = [&](const bool white) {
    picture.render(renderer, x, y, foreground);
    if (mappedInput.hasTouch()) {
      renderer.fillRect(0, 0, BACK_BOX_WIDTH, BACK_BOX_HEIGHT, !white);
      return;
    }
    const int width = renderer.getScreenWidth();
    const int height = renderer.getScreenHeight();
    const Rect safe = UITheme::getInstance().getScreenSafeArea(renderer, true, false);
    renderer.fillRect(0, 0, width, safe.y, !white);
    renderer.fillRect(0, safe.y + safe.height, width, height - safe.y - safe.height, !white);
    renderer.fillRect(0, 0, safe.x, height, !white);
    renderer.fillRect(safe.x + safe.width, 0, width - safe.x - safe.width, height, !white);
  };

  renderer.clearScreen(ReaderUtils::readerBackgroundColor());
  picture.prepareCache();  // extracts the original when only the page-sized copy is on the card
  // Books from the optimizer bring a prepared picture, which prepareCache() enlarges: nothing to decode then.
  const auto drawn = [&picture] { return picture.needsDecode() || picture.hasValidCache(); };
  drawPicture(foreground);
  const bool ok = drawn();

  char label[12];
  if (mappedInput.hasTouch()) {
    snprintf(label, sizeof(label), "< %dx", zoom);
    renderer.drawRect(0, 0, BACK_BOX_WIDTH, BACK_BOX_HEIGHT, foreground);
    renderer.drawText(UI_12_FONT_ID, 16, (BACK_BOX_HEIGHT - renderer.getLineHeight(UI_12_FONT_ID)) / 2, label,
                      foreground);
  } else {
    snprintf(label, sizeof(label), "%dx", zoom < MAX_ZOOM ? zoom + 1 : MIN_ZOOM);
    const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), label, tr(STR_DIR_LEFT),
                                              tr(STR_DIR_RIGHT));
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  if (!ok) {
    renderer.drawCenteredText(UI_12_FONT_ID, renderer.getScreenHeight() / 2, tr(STR_IMAGE_OPEN_FAILED), foreground);
  }

  int fullRefreshNow = 1;
  const bool gray = ok && drawGray;
  ReaderUtils::displayWithRefreshCycle(renderer, fullRefreshNow,
                                       gray && renderer.combinesGrayscaleBase()
                                           ? ReaderUtils::PageRefresh::GrayscaleBase
                                           : ReaderUtils::PageRefresh::Blocking);
  if (!gray) return;
  ReaderUtils::renderAntiAliased(renderer, [&] { drawPicture(false); });
  if (!drawn()) {
    // X3/X4: the saved page and the decoder together can be too much. Show it again in black and white.
    drawGray = false;
    ImageBlock::clearSessionRenderFailures();
    requestUpdate();
  }
}
