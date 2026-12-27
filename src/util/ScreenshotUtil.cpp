#include "ScreenshotUtil.h"

#include <Arduino.h>
#include <BitmapHelpers.h>
#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <Logging.h>

#include <cstring>
#include <string>

#include "Bitmap.h"  // Required for BmpHeader struct definition
#include "activities/Activity.h"

void ScreenshotUtil::buildFilename(const ScreenshotInfo& info, char* buf, size_t bufSize) {
  const unsigned long ts = millis();

  if (info.readerType == ScreenshotInfo::ReaderType::None || info.title[0] == '\0') {
    snprintf(buf, bufSize, "/screenshots/screenshot-%lu.bmp", ts);
    return;
  }

  char sanitizedTitle[64];
  FsHelpers::sanitizePathComponentForFat32(info.title, sanitizedTitle, sizeof(sanitizedTitle));
  if (sanitizedTitle[0] == '\0') {
    snprintf(buf, bufSize, "/screenshots/screenshot-%lu.bmp", ts);
    return;
  }

  int pct = info.progressPercent;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;

  // Display spine index as 1-based for user-facing filenames
  const int chapterNum = info.spineIndex + 1;

  if (info.readerType == ScreenshotInfo::ReaderType::Epub && info.spineIndex >= 0) {
    snprintf(buf, bufSize, "/screenshots/%s/%s_ch%d_p%d_%dpct_%lu.bmp", sanitizedTitle, sanitizedTitle, chapterNum,
             info.currentPage, pct, ts);
  } else {
    snprintf(buf, bufSize, "/screenshots/%s/%s_p%d_%dpct_%lu.bmp", sanitizedTitle, sanitizedTitle, info.currentPage,
             pct, ts);
  }

  // Truncate title if total path exceeds FAT32 limit
  if (strlen(buf) > 255) {
    size_t titleLen = strlen(sanitizedTitle);
    size_t overhead = strlen(buf) - 2 * titleLen;
    if (overhead < 255) {
      size_t maxTitleLen = (255 - overhead) / 2;
      // Walk back to a valid UTF-8 boundary to avoid corrupting multibyte characters
      while (maxTitleLen > 0 && (sanitizedTitle[maxTitleLen] & 0xC0) == 0x80) {
        maxTitleLen--;
      }
      sanitizedTitle[maxTitleLen] = '\0';
      if (info.readerType == ScreenshotInfo::ReaderType::Epub && info.spineIndex >= 0) {
        snprintf(buf, bufSize, "/screenshots/%s/%s_ch%d_p%d_%dpct_%lu.bmp", sanitizedTitle, sanitizedTitle, chapterNum,
                 info.currentPage, pct, ts);
      } else {
        snprintf(buf, bufSize, "/screenshots/%s/%s_p%d_%dpct_%lu.bmp", sanitizedTitle, sanitizedTitle, info.currentPage,
                 pct, ts);
      }
    } else {
      snprintf(buf, bufSize, "/screenshots/screenshot-%lu.bmp", ts);
    }
  }
}

void ScreenshotUtil::takeScreenshot(GfxRenderer& renderer) {
  ScreenshotInfo info = activityManager.getScreenshotInfo();
  char filename[256];
  buildFilename(info, filename, sizeof(filename));

  bool saved = saveFramebufferAsBmp(filename, renderer);
  if (saved) {
    LOG_DBG("SCR", "Screenshot saved to %s", filename);
  } else {
    LOG_ERR("SCR", "Failed to save screenshot");
    return;
  }

  // Invert only the border so feedback never depends on allocating a second
  // framebuffer. Applying the same operation again restores the exact pixels.
  int marginTop, marginRight, marginBottom, marginLeft;
  renderer.getOrientedViewableTRBL(&marginTop, &marginRight, &marginBottom, &marginLeft);
  constexpr int borderWidth = 2;
  const int x = marginLeft + 1;
  const int y = marginTop + 1;
  const int width = renderer.getScreenWidth() - marginLeft - marginRight - 3;
  const int height = renderer.getScreenHeight() - marginTop - marginBottom - 3;
  const auto invertBorder = [&renderer, x, y, width, height]() {
    renderer.invertRect(x, y, width, borderWidth);
    renderer.invertRect(x, y + height - borderWidth, width, borderWidth);
    renderer.invertRect(x, y + borderWidth, borderWidth, height - borderWidth * 2);
    renderer.invertRect(x + width - borderWidth, y + borderWidth, borderWidth, height - borderWidth * 2);
  };
  invertBorder();
  renderer.displayBuffer();
  delay(1000);
  invertBorder();
  renderer.displayBuffer(HalDisplay::RefreshMode::HALF_REFRESH);
}

bool ScreenshotUtil::saveFramebufferAsBmp(const char* filename, const GfxRenderer& renderer) {
  const uint8_t* framebuffer = renderer.getFrameBuffer();
  if (!framebuffer) return false;

  // The picture is saved the way the screen is held.
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  const int panelWidth = renderer.getDisplayWidth();
  const int panelHeight = renderer.getDisplayHeight();
  const auto orientation = renderer.getOrientation();

  const std::string path(filename);
  const size_t lastSlash = path.find_last_of('/');
  if (lastSlash != std::string::npos && !Storage.ensureDirectoryExists(path.substr(0, lastSlash).c_str())) return false;

  HalFile file;
  if (!Storage.openFileForWrite("SCR", filename, file)) return false;

  BmpHeader header;
  createBmpHeader(&header, width, height, BmpRowOrder::BottomUp);
  bool ok = file.write(reinterpret_cast<uint8_t*>(&header), sizeof(header)) == sizeof(header);

  uint8_t rowBuffer[(800 + 31) / 32 * 4];  // the longer side of the largest panel
  const size_t rowBytes = (width + 31) / 32 * 4;
  ok = ok && rowBytes <= sizeof(rowBuffer);

  for (int y = height - 1; ok && y >= 0; y--) {  // BMP rows start at the bottom
    memset(rowBuffer, 0, rowBytes);
    for (int x = 0; x < width; x++) {
      // GfxRenderer's logical-to-panel transform.
      int panelX = x;
      int panelY = y;
      if (orientation == GfxRenderer::Portrait) {
        panelX = y;
        panelY = panelHeight - 1 - x;
      } else if (orientation == GfxRenderer::PortraitInverted) {
        panelX = panelWidth - 1 - y;
        panelY = x;
      } else if (orientation == GfxRenderer::LandscapeClockwise) {
        panelX = panelWidth - 1 - x;
        panelY = panelHeight - 1 - y;
      }
      const uint8_t byte = framebuffer[panelY * renderer.getDisplayWidthBytes() + panelX / 8];
      rowBuffer[x / 8] |= ((byte >> (7 - panelX % 8)) & 1) << (7 - x % 8);
    }
    ok = file.write(rowBuffer, rowBytes) == rowBytes;
  }

  ok = file.close() && ok;
  if (!ok) Storage.remove(filename);
  return ok;
}
