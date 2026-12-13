#pragma once

#include <functional>
#include <string>
#include <vector>

#include "../Activity.h"
#include "components/UITheme.h"

// A footnote in a window over the page. Finishes with a result for "Full Page", cancelled for "Close".
class FootnotePopupActivity final : public Activity {
 public:
  // drawPage paints the book page behind the window into the framebuffer, without showing it.
  FootnotePopupActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, std::string text, int fontId,
                        std::function<void()> drawPage)
      : Activity("FootnotePopup", renderer, mappedInput),
        text_(std::move(text)),
        fontId_(fontId),
        drawPage_(std::move(drawPage)) {}

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isReaderActivity() const override { return true; }
  bool allowPowerAsConfirmInReaderMode() const override { return true; }

 private:
  void close(bool fullPage);
  void wrapText(int width, int maxLines);

  std::string text_;
  int fontId_;
  std::function<void()> drawPage_;
  std::vector<std::string> lines_;
  Rect fullPageButton_{0, 0, 0, 0};
};
