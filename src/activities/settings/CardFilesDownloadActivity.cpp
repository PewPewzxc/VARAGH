#include "CardFilesDownloadActivity.h"

#include <GfxRenderer.h>
#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <SdCardFontRegistry.h>
#include <WiFi.h>

#include <cstdio>
#include <span>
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
constexpr char HYPHENATION_DIR[] = "/.crosspoint/hyphenation";
constexpr const char* BITTER_FILES[] = {"bitter_regular.ttf", "bitter_bold.ttf", "bitter_italic.ttf",
                                        "bitter_bolditalic.ttf"};
constexpr const char* HYPHENATION_FILES[] = {"hyph-es.bin", "hyph-fr.bin", "hyph-pl.bin",
                                             "hyph-ru.bin", "hyph-sv.bin", "hyph-uk.bin"};

std::span<const char* const> filesFor(const CardFilesDownloadActivity::Kind kind) {
  if (kind == CardFilesDownloadActivity::Kind::Bitter) return BITTER_FILES;
  return HYPHENATION_FILES;
}

}  // namespace

void CardFilesDownloadActivity::onEnter() {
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

void CardFilesDownloadActivity::onExit() {
  Activity::onExit();
  if (shouldTearDownWifiOnExit && WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(false);
    delay(30);
    WiFi.mode(WIFI_OFF);
  }
}

void CardFilesDownloadActivity::download() {
  std::string folder = HYPHENATION_DIR;
  if (kind == Kind::Bitter) {
    // An existing Bitter folder keeps its place; a new one goes where new fonts go.
    const char* fontRoot = SdCardFontRegistry::findFamilyRoot(BITTER_SD_FAMILY);
    if (!fontRoot) fontRoot = SdCardFontRegistry::defaultWriteRoot();
    Storage.mkdir(fontRoot);
    folder = std::string(fontRoot) + "/" + BITTER_SD_FAMILY;
  }
  Storage.mkdir(folder.c_str());

  for (const char* name : filesFor(kind)) {
    const std::string dest = folder + "/" + name;
    if (!Storage.exists(dest.c_str())) {  // a file already on the card is kept
      const std::string temp = dest + ".part";
      Storage.remove(temp.c_str());
      const auto result = HttpDownloader::downloadToFile(std::string(FILES_RELEASE) + name, temp);
      // A cut-off file is never installed: the font or table loader would trip over it.
      if (result != HttpDownloader::OK || !Storage.rename(temp.c_str(), dest.c_str())) {
        LOG_ERR("CFILES", "Download failed: %s (%d)", name, static_cast<int>(result));
        Storage.remove(temp.c_str());
        sdFontSystem.markRegistryDirty();
        state = FAILED;
        requestUpdate();
        return;
      }
    }
    ++filesDone;
    requestUpdateAndWait();  // the bar moves one step
  }
  if (kind == Kind::Hyphenation) {  // a book open in one of the languages lays its pages out again
    state = DONE;
    requestUpdate();
    return;
  }
  sdFontSystem.markRegistryDirty();  // Font Family finds Bitter without a restart, and selects it
  finish();
}

void CardFilesDownloadActivity::loop() {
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

void CardFilesDownloadActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const Rect header = TouchHeaderBackButton::headerRect(renderer, mappedInput);
  const char* title = kind == Kind::Bitter ? tr(STR_BITTER) : tr(STR_HYPHENATION_MORE);
  if (mappedInput.hasTouchHardware()) {
    TouchHeaderBackButton::draw(renderer, header, title, false);
  } else {
    GUI.drawHeader(renderer, header, title);
  }
  const int midY = renderer.getScreenHeight() / 2;
  const auto drawNote = [this](int y, const char* text) {
    for (const auto& line : renderer.wrappedText(UI_10_FONT_ID, text, renderer.getScreenWidth() - 40, 2)) {
      renderer.drawCenteredText(UI_10_FONT_ID, y, line.c_str());
      y += renderer.getLineHeight(UI_10_FONT_ID);
    }
  };
  if (state == DOWNLOADING) {
    renderer.drawCenteredText(UI_12_FONT_ID, midY - 40, tr(STR_DOWNLOADING));
    const int w = renderer.getScreenWidth() * 2 / 3;
    const int x = (renderer.getScreenWidth() - w) / 2;
    renderer.drawRect(x, midY, w, 20, 2, true);
    renderer.fillRect(x + 4, midY + 4, (w - 8) * filesDone / static_cast<int>(filesFor(kind).size()), 12);
  } else {
    const bool done = state == DONE;
    renderer.drawCenteredText(UI_12_FONT_ID, midY - 20, done ? tr(STR_DONE) : tr(STR_DOWNLOAD_FAILED), true,
                              EpdFontFamily::BOLD);
    if (!done) drawNote(midY + 10, tr(STR_EXTRA_FILES_COPY_HINT));
    const auto labels = mappedInput.mapLabels(mappedInput.withBackArrow(tr(STR_BACK)), "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  if (kind == Kind::Hyphenation) {
    drawNote(midY + 70, tr(STR_HYPHENATION_MORE_LIST));
  }
  renderer.displayBuffer(screenTransitionRefresh.modeFor(static_cast<uint8_t>(state)));
}
