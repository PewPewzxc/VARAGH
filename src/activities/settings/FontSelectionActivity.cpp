#include "FontSelectionActivity.h"

#include "CardFilesDownloadActivity.h"

#include "BuiltinBitter.h"

#include <FontCacheManager.h>
#include <FreeInkApp.h>
#include <GfxRenderer.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>
#if CROSSINK_SCALABLE_FONTS
#include <ScalableBuiltins.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "MappedInputManager.h"
#include "ReaderFontSizeStep.h"
#include "SdCardFontSystem.h"
#include "SilentRestart.h"
#include "activities/ActivityManager.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "components/UIThemeTokens.h"
#include "components/UiAppHelpers.h"
#include "components/icons/varaghIcons.h"
#include "fontIds.h"
#include "util/FontFamilyLabel.h"

namespace fui = freeink::ui;
namespace {
constexpr int ROW_H = 62;
constexpr int SIDE = 24;
constexpr int STEP_D = 44;
constexpr int STEP_VALUE_W = 96;
constexpr int SECTION_H = 44;
constexpr int SPACING_STEP = 5;
// The sample: the three languages the reader is built to show well.
constexpr const char* SAMPLE_EN = "She read by the window until dark.";
constexpr const char* SAMPLE_DE = "\xc3\x9c" "ber den D\xc3\xa4" "chern wird es fr\xc3\xbch still.";
constexpr const char* SAMPLE_FA = "\u06a9\u0646\u0627\u0631 \u067e\u0646\u062c\u0631\u0647 \u062a\u0627 \u062a\u0627\u0631\u06cc\u06a9\u06cc \u062e\u0648\u0627\u0646\u062f.";

uint8_t closestSizeIndex(const std::vector<uint8_t>& sizes, const uint8_t targetPointSize) {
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

void queueFontIntegrityAlert() {
  std::snprintf(APP_STATE.pendingAlertTitle, sizeof(APP_STATE.pendingAlertTitle), "%s", tr(STR_ERROR_MSG));
  std::snprintf(APP_STATE.pendingAlertBody, sizeof(APP_STATE.pendingAlertBody), "%s", tr(STR_FONT_DATA_UNREADABLE));
  APP_STATE.pendingAlertGoHomeOnBack.store(false, std::memory_order_relaxed);
  APP_STATE.hasPendingAlert.store(true, std::memory_order_release);
}

int findCurrentFontIndex(const SdCardFontRegistry* registry, const char* sdFontFamilyName, uint8_t fontFamily) {
  if (sdFontFamilyName[0] != '\0' && registry) {
    const auto& families = registry->getFamilies();
    for (int i = 0; i < static_cast<int>(families.size()); i++) {
      if (families[i].name == sdFontFamilyName) {
        return CrossPointSettings::BUILTIN_FONT_COUNT + i;
      }
    }
  }

  return fontFamily < CrossPointSettings::BUILTIN_FONT_COUNT ? fontFamily : 0;
}
}  // namespace

FontSelectionActivity::FontSelectionActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                             const SdCardFontRegistry* registry)
    : Activity("FontSelect", renderer, mappedInput), registry_(registry), uiTarget_(makeUiTarget(renderer)) {}

void FontSelectionActivity::onEnter() {
  Activity::onEnter();
  if (registry_ == &sdFontSystem.registry()) {
    RenderLock lock;
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP), true);
    sdFontSystem.refreshIfDirty();
    sdFontSystem.ensureLoaded(renderer);
  }
  buildFontList();
  // Downloading restarts into the font manager, which a book's own settings would not survive.
  showGetMore_ = !activityManager.isReaderActivity();
  selectedRow_ = FirstFontRow + currentFontIndex();
  topFont_ = std::max(0, currentFontIndex() - visibleFontRows() + 1);
  requestUpdate();
}

void FontSelectionActivity::buildFontList() {
  fonts_.clear();
  fonts_.reserve(CrossPointSettings::BUILTIN_FONT_COUNT + (registry_ ? registry_->getFamilyCount() : 0));
  fonts_.push_back({I18N.get(StrId::STR_LEXEND_DECA), true, 0});
#if CROSSINK_BUILTIN_BITTER
  fonts_.push_back({I18N.get(StrId::STR_BITTER), true, 1});
#else
  // Bitter is a download on this reader: once installed it is listed with the SD fonts below.
  if (!registry_ || !registry_->findFamily(BITTER_SD_FAMILY)) {
#if CROSSINK_SCALABLE_FONTS
    // Choosing it downloads the four TTF faces (CardFilesDownloadActivity), then selects it.
    fonts_.push_back(
        {std::string(I18N.get(StrId::STR_BITTER)) + " (" + tr(STR_LANGUAGE_PACK_TAG) + ", 0.6 MB)", true, 1});
#else
    fonts_.push_back({std::string(I18N.get(StrId::STR_BITTER)) + " (" + tr(STR_LANGUAGE_PACK_TAG) + ")", true, 1});
#endif
  }
#endif
  if (registry_) {
    const auto& families = registry_->getFamilies();
    for (int i = 0; i < static_cast<int>(families.size()); i++) {
      fonts_.push_back({families[i].name, false, static_cast<uint8_t>(CrossPointSettings::BUILTIN_FONT_COUNT + i)});
    }
  }
}

int FontSelectionActivity::currentFontIndex() const {
  const int setting = findCurrentFontIndex(registry_, SETTINGS.sdFontFamilyName, SETTINGS.fontFamily);
  for (int i = 0; i < static_cast<int>(fonts_.size()); i++) {
    if (fonts_[i].settingIndex == setting) return i;
  }
  return 0;
}

std::vector<uint8_t> FontSelectionActivity::pointSizes() const {
  if (registry_ && SETTINGS.sdFontFamilyName[0] != '\0') {
    const auto* family = registry_->findFamily(SETTINGS.sdFontFamilyName);
    if (family && !family->files.empty()) return family->availableSizes();
  }
  return std::vector<uint8_t>(std::begin(BUILTIN_READER_FONT_SIZES), std::end(BUILTIN_READER_FONT_SIZES));
}

void FontSelectionActivity::setPointSize(const uint8_t size) {
  if (size == SETTINGS.readerFontPointSize) return;
  {
    RenderLock lock;
    const uint8_t previous = SETTINGS.readerFontPointSize;
    SETTINGS.readerFontPointSize = size;
    sdFontSystem.ensureLoaded(renderer);
    if (SETTINGS.getReaderFontId() == 0) {
      SETTINGS.readerFontPointSize = previous;
      sdFontSystem.ensureLoaded(renderer);
    }
  }
  SETTINGS.saveToFile();
  requestUpdate();
}

void FontSelectionActivity::stepSize(const int delta) {
  const auto sizes = pointSizes();
  if (sizes.empty()) return;
  const int at = static_cast<int>(closestSizeIndex(sizes, SETTINGS.readerFontPointSize));
  setPointSize(sizes[std::clamp(at + delta, 0, static_cast<int>(sizes.size()) - 1)]);
}

void FontSelectionActivity::stepSpacing(const int delta) {
  const int next = SETTINGS.lineHeightPercent + delta * SPACING_STEP;
  SETTINGS.lineHeightPercent = CrossPointSettings::clampedLineHeightPercent(static_cast<uint8_t>(
      std::clamp(next, static_cast<int>(CrossPointSettings::MIN_LINE_HEIGHT_PERCENT),
                 static_cast<int>(CrossPointSettings::MAX_LINE_HEIGHT_PERCENT))));
  SETTINGS.saveToFile();
  requestUpdate();
}

void FontSelectionActivity::openSizeSheet() {
  const auto sizes = pointSizes();
  if (sizes.empty()) return;
  std::vector<std::string> options;
  for (const uint8_t size : sizes) options.push_back(std::to_string(size) + " pt");
  optionPopup_.show(StrId::STR_FONT_SIZE, options, closestSizeIndex(sizes, SETTINGS.readerFontPointSize),
                    [this, sizes](const int selected) { setPointSize(sizes[selected]); });
  requestUpdate();
}

void FontSelectionActivity::openSpacingSheet() {
  std::vector<std::string> options;
  std::vector<uint8_t> values;
  for (int v = CrossPointSettings::MIN_LINE_HEIGHT_PERCENT; v <= CrossPointSettings::MAX_LINE_HEIGHT_PERCENT;
       v += SPACING_STEP) {
    values.push_back(static_cast<uint8_t>(v));
    options.push_back(std::to_string(v) + "%");
  }
  const int current = (SETTINGS.lineHeightPercent - CrossPointSettings::MIN_LINE_HEIGHT_PERCENT) / SPACING_STEP;
  optionPopup_.show(StrId::STR_LINE_SPACING, options, current, [this, values](const int selected) {
    SETTINGS.lineHeightPercent = values[selected];
    SETTINGS.saveToFile();
  });
  requestUpdate();
}

void FontSelectionActivity::selectFont(const int index) {
  const auto font = fonts_[index];
#if !CROSSINK_BUILTIN_BITTER
  if (font.isBuiltin && font.settingIndex == CrossPointSettings::BITTER) {
#if CROSSINK_SCALABLE_FONTS
    startActivityForResult(std::make_unique<CardFilesDownloadActivity>(renderer, mappedInput,
                                                                       CardFilesDownloadActivity::Kind::Bitter),
                           [this](const ActivityResult&) { selectDownloadedBitter(); });
#else
    // Not on the card yet (button readers without TTF support): say where it comes from, change nothing.
    RenderLock lock;
    GUI.drawPopup(renderer, tr(STR_BITTER_DOWNLOAD_HINT), true);
    delay(2000);
    requestUpdate();
#endif
    return;
  }
#endif
  if (index == currentFontIndex()) return;
  const uint8_t previousFamily = SETTINGS.fontFamily;
  const uint8_t previousPointSize = SETTINGS.readerFontPointSize;
  char previousSdFamily[sizeof(SETTINGS.sdFontFamilyName)];
  std::memcpy(previousSdFamily, SETTINGS.sdFontFamilyName, sizeof(previousSdFamily));
  {
    RenderLock lock;
    GUI.drawPopup(renderer, tr(STR_LOADING_POPUP), true);
    if (font.isBuiltin) {
      SETTINGS.fontFamily = font.settingIndex;
      SETTINGS.sdFontFamilyName[0] = '\0';
      SETTINGS.readerFontPointSize = closestBuiltinReaderPointSize(previousPointSize);
      sdFontSystem.ensureLoaded(renderer);
    } else if (registry_) {
      const auto& families = registry_->getFamilies();
      const int sdIdx = font.settingIndex - CrossPointSettings::BUILTIN_FONT_COUNT;
      if (sdIdx >= static_cast<int>(families.size())) return;
      const std::vector<uint8_t> sizes = families[sdIdx].availableSizes();
      if (sizes.empty()) return;
      SETTINGS.readerFontPointSize = sizes[closestSizeIndex(sizes, previousPointSize)];
      std::snprintf(SETTINGS.sdFontFamilyName, sizeof(SETTINGS.sdFontFamilyName), "%s", families[sdIdx].name.c_str());
      sdFontSystem.ensureLoaded(renderer);
      if (sdFontSystem.lastLoadHadIntegrityWarning()) queueFontIntegrityAlert();
      if (sdFontSystem.resolveFontId(SETTINGS.sdFontFamilyName, SETTINGS.readerFontPointSize) == 0) {
        LOG_ERR("FONT", "Cannot select SD font: %s", SETTINGS.sdFontFamilyName);
        SETTINGS.fontFamily = previousFamily;
        SETTINGS.readerFontPointSize = previousPointSize;
        std::memcpy(SETTINGS.sdFontFamilyName, previousSdFamily, sizeof(previousSdFamily));
        sdFontSystem.ensureLoaded(renderer);
      }
    }
  }
  SETTINGS.saveToFile();
  requestUpdate();
}

// Back from the Bitter download: select it if all of it is on the card now.
void FontSelectionActivity::selectDownloadedBitter() {
  {
    RenderLock lock;
    sdFontSystem.refreshIfDirty();
    buildFontList();
  }
  for (int i = 0; i < static_cast<int>(fonts_.size()); i++) {
    if (!fonts_[i].isBuiltin && fonts_[i].name == BITTER_SD_FAMILY) {
      selectFont(i);
      break;
    }
  }
  requestUpdate();
}

void FontSelectionActivity::activateRow(const int row) {
  if (row == SizeRow) {
    openSizeSheet();
  } else if (row == SpacingRow) {
    openSpacingSheet();
  } else if (row - FirstFontRow < static_cast<int>(fonts_.size())) {
    selectFont(row - FirstFontRow);
  } else {
    SETTINGS.saveToFile();
    silentRestartToManageFonts();
  }
}

int FontSelectionActivity::headerBottom() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return metrics.topPadding + TouchHeaderBackButton::height(metrics, mappedInput) + metrics.verticalSpacing;
}

int FontSelectionActivity::sampleHeight() const { return renderer.getScreenHeight() * 34 / 100; }

int FontSelectionActivity::visibleFontRows() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int used = headerBottom() + sampleHeight() + ROW_H * (showGetMore_ ? 3 : 2) + SECTION_H +
                   metrics.buttonHintsHeight;
  return std::max(1, (renderer.getScreenHeight() - used) / ROW_H);
}

bool FontSelectionActivity::rowRect(const int row, Rect& rect) const {
  const int width = renderer.getScreenWidth();
  const int top = headerBottom() + sampleHeight() + 6;
  const int fontTop = top + ROW_H * 2 + SECTION_H;
  if (row < FirstFontRow) {
    rect = Rect{0, top + ROW_H * row, width, ROW_H};
    return true;
  }
  const int font = row - FirstFontRow;
  const int shown = std::min(visibleFontRows(), static_cast<int>(fonts_.size()));
  if (font >= static_cast<int>(fonts_.size())) {
    rect = Rect{0, fontTop + ROW_H * shown, width, ROW_H};
    return showGetMore_;
  }
  if (font < topFont_ || font >= topFont_ + shown) return false;
  rect = Rect{0, fontTop + ROW_H * (font - topFont_), width, ROW_H};
  return true;
}

Rect FontSelectionActivity::stepRect(const Rect& row, const int side) const {
  const int right = row.x + row.width - SIDE;
  const int x = side > 0 ? right - STEP_D : right - STEP_D * 2 - STEP_VALUE_W;
  return Rect{x, row.y + (row.height - STEP_D) / 2, STEP_D, STEP_D};
}

void FontSelectionActivity::loop() {
  if (optionPopup_.handleInput(mappedInput, [this] { requestUpdate(); })) return;
  if (TouchHeaderBackButton::wasTapped(mappedInput, renderer) ||
      mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    mappedInput.suppressNextBackRelease();
    finish();
    return;
  }
  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    activateRow(selectedRow_);
    return;
  }

  int tx = 0;
  int ty = 0;
  if (mappedInput.wasScreenTapped(tx, ty)) {
    const auto inside = [tx, ty](const Rect& r, const int grow) {
      return tx >= r.x - grow && tx < r.x + r.width + grow && ty >= r.y - grow && ty < r.y + r.height + grow;
    };
    for (int row = 0; row < rowCount(); row++) {
      Rect rect;
      if (!rowRect(row, rect) || !inside(rect, 0)) continue;
      selectedRow_ = row;
      if (row < FirstFontRow) {
        for (const int side : {-1, +1}) {
          if (!inside(stepRect(rect, side), 10)) continue;
          if (row == SizeRow) {
            stepSize(side);
          } else {
            stepSpacing(side);
          }
          return;
        }
      }
      activateRow(row);
      return;
    }
    return;
  }

  const int fontCount = static_cast<int>(fonts_.size());
  const auto swipe = mappedInput.wasSwipe();
  if (swipe == MappedInputManager::SwipeDir::Up || swipe == MappedInputManager::SwipeDir::Down) {
    const int shown = visibleFontRows();
    const int next = std::clamp(topFont_ + (swipe == MappedInputManager::SwipeDir::Up ? shown : -shown), 0,
                                std::max(0, fontCount - shown));
    if (next != topFont_) {
      topFont_ = next;
      requestUpdate();
    }
    return;
  }

  const auto move = [this, fontCount](const int row) {
    selectedRow_ = row;
    const int font = row - FirstFontRow;
    if (font >= 0 && font < fontCount) {
      if (font < topFont_) topFont_ = font;
      if (font >= topFont_ + visibleFontRows()) topFont_ = font - visibleFontRows() + 1;
    }
    requestUpdate();
  };
  buttonNavigator_.onNextRelease([this, &move] { move(ButtonNavigator::nextIndex(selectedRow_, rowCount())); });
  buttonNavigator_.onPreviousRelease([this, &move] { move(ButtonNavigator::previousIndex(selectedRow_, rowCount())); });
}

void FontSelectionActivity::drawSample(const Rect& box) const {
  renderer.drawRoundedRect(box.x, box.y, box.width, box.height, 2, 14, true);
  const int fontId = SETTINGS.getReaderFontId();
  if (fontId == 0) return;
  if (auto* fcm = renderer.getFontCacheManager()) {
    // Prepare all three together: an SD font's prewarm replaces the active glyph set.
    const std::string all = std::string(SAMPLE_EN) + " " + SAMPLE_DE + " " + SAMPLE_FA + " \xe2\x80\xa6";
    if (!fcm->prewarmCache(fontId, all.c_str(), 0x01)) LOG_ERR("FONT", "Cannot prepare font sample glyphs");
  }
  const int pad = 14;
  const int width = box.width - pad * 2;
  const int step = std::max(1, renderer.getLineHeight(fontId) * SETTINGS.lineHeightPercent / 100);
  int y = box.y + pad;
  renderer.beginTextClip(box.x + 2, box.y + 2, box.width - 4, box.height - 4);
  for (const char* paragraph : {SAMPLE_EN, SAMPLE_DE, SAMPLE_FA}) {
    const bool rtl = paragraph == SAMPLE_FA;
    for (const auto& line : renderer.wrappedText(fontId, paragraph, width, 6)) {
      const int x = rtl ? box.x + pad + width - renderer.getTextWidth(fontId, line.c_str()) : box.x + pad;
      renderer.drawText(fontId, x, y, line.c_str());
      y += step;
    }
  }
  renderer.endTextClip();
}

void FontSelectionActivity::drawStepRow(const Rect& row, const char* label, const char* value) {
  const int font = UI_12_FONT_ID;
  const int textY = row.y + (row.height - renderer.getLineHeight(font)) / 2;
  renderer.drawText(font, row.x + SIDE, textY, label);
  for (const int side : {-1, +1}) {
    const Rect button = stepRect(row, side);
    renderer.drawRoundedRect(button.x, button.y, button.width, button.height, 2, button.width / 2, true);
    const auto& icon = side < 0 ? icon_v_minus_24 : icon_v_plus_24;
    uiTarget_.bitmap(fui::Rect{static_cast<int16_t>(button.x), static_cast<int16_t>(button.y),
                               static_cast<int16_t>(button.width), static_cast<int16_t>(button.height)},
                     fui::bitmapFromIcon(icon), fui::BitmapMode::Center);
  }
  const Rect minus = stepRect(row, -1);
  const int valueW = renderer.getTextWidth(font, value, EpdFontFamily::BOLD);
  renderer.drawText(font, minus.x + STEP_D + (STEP_VALUE_W - valueW) / 2, textY, value, true, EpdFontFamily::BOLD);
}

void FontSelectionActivity::render(RenderLock&&) {
  if (optionPopup_.processRender(renderer, mappedInput)) return;
  renderer.clearScreen();

  const Rect header = TouchHeaderBackButton::headerRect(renderer, mappedInput);
  if (mappedInput.hasTouchHardware()) {
    TouchHeaderBackButton::draw(renderer, uiTarget_, header, tr(STR_FONT_AND_SIZE), false);
  } else {
    GUI.drawHeader(renderer, header, tr(STR_FONT_AND_SIZE));
  }
  const int width = renderer.getScreenWidth();
  drawSample(Rect{SIDE - 4, headerBottom(), width - (SIDE - 4) * 2, sampleHeight()});

  const bool focusShown = freeink::ui::focusRowsVisible();
  const int current = currentFontIndex();
  for (int row = 0; row < rowCount(); row++) {
    Rect rect;
    if (!rowRect(row, rect)) continue;
    if (focusShown && row == selectedRow_) {
      renderer.fillRoundedRect(8, rect.y + 4, width - 16, rect.height - 8, 12, Color::LightGray);
    }
    char value[16];
    if (row == SizeRow) {
      std::snprintf(value, sizeof(value), "%u pt", static_cast<unsigned>(SETTINGS.readerFontPointSize));
      drawStepRow(rect, tr(STR_FONT_SIZE_SHORT), value);
      continue;
    }
    if (row == SpacingRow) {
      std::snprintf(value, sizeof(value), "%u%%", static_cast<unsigned>(SETTINGS.lineHeightPercent));
      drawStepRow(rect, tr(STR_LINE_SPACING), value);
      continue;
    }
    const int index = row - FirstFontRow;
    const bool getMore = index >= static_cast<int>(fonts_.size());
    // shortcut: only built-in fonts write their name in their own face; loading every
    // card font for its name costs seconds, so those use the menu font.
    int font = UI_12_FONT_ID;
    if (!getMore && fonts_[index].isBuiltin && (fonts_[index].settingIndex == 0 || CROSSINK_BUILTIN_BITTER)) {
#if CROSSINK_SCALABLE_FONTS
      font = scalableBuiltinReaderFontId(fonts_[index].settingIndex, 14);
#else
      font = LEXENDDECA_14_FONT_ID;
#if CROSSINK_BUILTIN_BITTER
      if (fonts_[index].settingIndex == CrossPointSettings::BITTER) font = BITTER_14_FONT_ID;
#endif
#endif
    }
    const int textY = rect.y + (rect.height - renderer.getLineHeight(font)) / 2;
    const char* name = getMore ? tr(STR_DOWNLOAD_FONTS) : fonts_[index].name.c_str();
    const bool isCurrent = !getMore && index == current;
    renderer.drawText(font, SIDE, textY, renderer.truncatedText(font, name, width - SIDE * 2 - 40).c_str(), true,
                      isCurrent ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR);
    const int cy = rect.y + rect.height / 2;
    const int right = width - SIDE;
    if (isCurrent) {
      renderer.drawLine(right - 22, cy, right - 15, cy + 7, 3, true);
      renderer.drawLine(right - 15, cy + 7, right - 1, cy - 8, 3, true);
    } else if (getMore) {
      renderer.drawLine(right - 10, cy - 8, right - 2, cy, 2, true);
      renderer.drawLine(right - 2, cy, right - 10, cy + 8, 2, true);
    }
    renderer.drawLine(SIDE, rect.y + rect.height - 1, width - SIDE, rect.y + rect.height - 1);
  }
  Rect spacing;
  rowRect(SpacingRow, spacing);
  const int sectionY = spacing.y + spacing.height + SECTION_H - renderer.getLineHeight(UI_10_FONT_ID) - 4;
  renderer.drawText(UI_10_FONT_ID, SIDE, sectionY, tr(STR_FONT_FAMILY), true, EpdFontFamily::BOLD);
  renderer.drawLine(SIDE, spacing.y + spacing.height + SECTION_H - 2, width - SIDE,
                    spacing.y + spacing.height + SECTION_H - 2);
  const int shown = visibleFontRows();
  const int count = static_cast<int>(fonts_.size());
  if (count > shown) {
    const int top = spacing.y + spacing.height + SECTION_H;
    const int height = shown * ROW_H;
    const int thumb = std::max(12, height * shown / count);
    renderer.fillRect(width - 8, top + (height - thumb) * topFont_ / std::max(1, count - shown), 4, thumb, true);
  }

  const auto labels =
      mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), tr(STR_SELECT), tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
