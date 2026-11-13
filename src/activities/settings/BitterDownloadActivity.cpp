#include "BitterDownloadActivity.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <SdCardFontRegistry.h>
#include <WiFi.h>

#include <cstdio>
#include <iterator>
#include <string>

#include "MappedInputManager.h"
#include "BuiltinBitter.h"
#include "SdCardFontSystem.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/TouchHeaderBackButton.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/HttpDownloader.h"

namespace {

// Bump the number only when a file's format changes; firmware versions share the release.
constexpr char FILES_RELEASE[] = "https://github.com/PewPewzxc/VARAGH/releases/download/card-files-1/";
constexpr const char* FILES[] = {"bitter_regular.ttf", "bitter_bold.ttf", "bitter_italic.ttf", "bitter_bolditalic.ttf"};

}  // namespace

void BitterDownloadActivity::onEnter() {
  Activity::onEnter();
  state = DOWNLOADING;
  filesDone = 0;
  started = WiFi.status() == WL_CONNECTED;
  if (started) {
    requestUpdate();
    return;
  }
  shouldTearDownWifiOnExit = true;
  WiFi.mode(WIFI_STA);
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) {
                           if (result.isCancelled) {
                             finish();
                             return;
                           }
                           started = true;
                           requestUpdate();
                         });
}

void BitterDownloadActivity::onExit() {
  Activity::onExit();
  if (shouldTearDownWifiOnExit && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    WiFi.mode(WIFI_OFF);
  }
}

void BitterDownloadActivity::download() {
  // An existing Bitter folder keeps its place; a new one goes where new fonts go.
  const char* fontRoot = SdCardFontRegistry::findFamilyRoot(BITTER_SD_FAMILY);
  if (!fontRoot) fontRoot = SdCardFontRegistry::defaultWriteRoot();
  const std::string fontDir = std::string(fontRoot) + "/" + BITTER_SD_FAMILY;
  Storage.mkdir(fontRoot);
  Storage.mkdir(fontDir.c_str());

  for (const char* name : FILES) {
    const std::string dest = fontDir + "/" + name;
    if (!Storage.exists(dest.c_str())) {  // a face already on the card is kept
      const std::string temp = dest + ".part";
      Storage.remove(temp.c_str());
      const auto result = HttpDownloader::downloadToFile(std::string(FILES_RELEASE) + name, temp);
      // A cut-off file is never installed: the font loader would trip over it.
      if (result != HttpDownloader::OK || !Storage.rename(temp.c_str(), dest.c_str())) {
        LOG_ERR("BITTER", "Download failed: %s (%d)", name, static_cast<int>(result));
        Storage.remove(temp.c_str());
        sdFontSystem.markRegistryDirty();
        state = FAILED;
        requestUpdate();
        return;
      }
    }
    ++filesDone;
    requestUpdateAndWait();  // the bar moves one quarter
  }
  sdFontSystem.markRegistryDirty();  // Font Family finds Bitter without a restart, and selects it
  finish();
}

void BitterDownloadActivity::loop() {
  if (state == DOWNLOADING) {
    if (!started) return;
    download();
    return;
  }
  int x = 0;
  int y = 0;
  if (TouchHeaderBackButton::wasTapped(mappedInput, renderer) ||
      mappedInput.wasPressed(MappedInputManager::Button::Back) || mappedInput.wasScreenTapped(x, y)) {
    finish();
  }
}

void BitterDownloadActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const Rect header = TouchHeaderBackButton::headerRect(renderer, mappedInput);
  if (mappedInput.hasTouchHardware()) {
    TouchHeaderBackButton::draw(renderer, header, tr(STR_BITTER), false);
  } else {
    GUI.drawHeader(renderer, header, tr(STR_BITTER));
  }
  const int midY = renderer.getScreenHeight() / 2;
  if (state == DOWNLOADING) {
    renderer.drawCenteredText(UI_12_FONT_ID, midY - 40, tr(STR_DOWNLOADING));
    // One quarter per face.
    const int w = renderer.getScreenWidth() * 2 / 3;
    const int x = (renderer.getScreenWidth() - w) / 2;
    renderer.drawRect(x, midY, w, 20, 2, true);
    renderer.fillRect(x + 4, midY + 4, (w - 8) * filesDone / static_cast<int>(std::size(FILES)), 12);
  } else {
    renderer.drawCenteredText(UI_12_FONT_ID, midY - 20, tr(STR_DOWNLOAD_FAILED), true, EpdFontFamily::BOLD);
    renderer.drawCenteredText(UI_10_FONT_ID, midY + 10, tr(STR_EXTRA_FILES_COPY_HINT));
    const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer(screenTransitionRefresh.modeFor(static_cast<uint8_t>(state)));
}
