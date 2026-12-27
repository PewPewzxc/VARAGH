#pragma once

#include <FreeInkUIGfxRenderer.h>
#include <SdCardFontRegistry.h>

#include <cstdint>
#include <string>
#include <vector>

#include "activities/Activity.h"
#include "components/OptionPopup.h"
#include "components/themes/BaseTheme.h"
#include "util/ButtonNavigator.h"

// Font & Size: a sample in the reading font above the size, the line spacing and
// the list of fonts. Every tap applies at once, so the sample shows the result.
class FontSelectionActivity final : public Activity {
 public:
  explicit FontSelectionActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                 const SdCardFontRegistry* registry);

  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  struct FontEntry {
    std::string name;
    bool isBuiltin;
    uint8_t settingIndex;
  };
  enum Row : int { SizeRow = 0, SpacingRow = 1, FirstFontRow = 2 };

  void buildFontList();
  int currentFontIndex() const;
  void activateRow(int row);
  void selectFont(int index);
  std::vector<uint8_t> pointSizes() const;
  void setPointSize(uint8_t size);
  void stepSize(int delta);
  void stepSpacing(int delta);
  void openSizeSheet();
  void openSpacingSheet();
  void selectDownloadedBitter();

  int rowCount() const { return FirstFontRow + static_cast<int>(fonts_.size()) + (showGetMore_ ? 1 : 0); }
  int headerBottom() const;
  int sampleHeight() const;
  int visibleFontRows() const;
  // Where a row sits on screen; false while it is scrolled out of the list.
  bool rowRect(int row, Rect& rect) const;
  Rect stepRect(const Rect& row, int side) const;
  void drawSample(const Rect& box) const;
  void drawStepRow(const Rect& row, const char* label, const char* value);

  const SdCardFontRegistry* registry_;
  ButtonNavigator buttonNavigator_;
  OptionPopup optionPopup_;
  std::vector<FontEntry> fonts_;
  freeink::ui::GfxRendererTarget uiTarget_;
  int selectedRow_ = 0;
  int topFont_ = 0;
  bool showGetMore_ = false;
};
