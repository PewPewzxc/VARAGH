#include "JpegToBmpConverter.h"

#include <GrayBmpWriter.h>
#include <HalDisplay.h>
#include <HalStorage.h>
#include <JPEGDEC.h>
#include <Logging.h>
#include <Memory.h>
#include <ProgressiveJpeg.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

// Max MCU height supported by any JPEG (4:2:0 chroma = 16 rows, 4:4:4 = 8 rows)
constexpr int MAX_MCU_HEIGHT = 16;
constexpr size_t JPEG_DECODER_SIZE = 20 * 1024;
constexpr size_t MIN_FREE_HEAP = JPEG_DECODER_SIZE + 32 * 1024;

// Static file pointer for JPEGDEC open callback.
// Safe in single-threaded embedded context; never accessed concurrently.
static FsFile* s_jpegFile = nullptr;

void* bmpJpegOpen(const char* /*filename*/, int32_t* size) {
  if (!s_jpegFile || !*s_jpegFile) return nullptr;
  s_jpegFile->seek(0);
  *size = static_cast<int32_t>(s_jpegFile->size());
  return s_jpegFile;
}

void bmpJpegClose(void* /*handle*/) {
  // Caller owns the file — do not close it here
}

int32_t bmpJpegRead(JPEGFILE* pFile, uint8_t* pBuf, int32_t len) {
  auto* f = reinterpret_cast<FsFile*>(pFile->fHandle);
  if (!f) return 0;
  int32_t n = f->read(pBuf, len);
  if (n < 0) n = 0;
  pFile->iPos += n;
  return n;
}

int32_t bmpJpegSeek(JPEGFILE* pFile, int32_t pos) {
  auto* f = reinterpret_cast<FsFile*>(pFile->fHandle);
  if (!f || !f->seek(pos)) return -1;
  pFile->iPos = pos;
  return pos;
}

// Context passed to the JPEGDEC draw callback via setUserPointer()
struct BmpConvertCtx {
  GrayBmpWriter* bmp;
  int srcWidth;
  int srcHeight;
  // One MCU row (up to MAX_MCU_HEIGHT source rows of srcWidth pixels), filled
  // column by column as JPEGDEC callbacks arrive.
  uint8_t* mcuBuf;
};

// JPEGDEC draw callback — receives one MCU-width × MCU-height block at a time,
// in left-to-right, top-to-bottom order (baseline JPEG).
// Accumulates columns into mcuBuf; once the last column arrives (completing the MCU
// row), applies scaling + dithering and writes packed BMP rows to bmpOut.
int bmpDrawCallback(JPEGDRAW* pDraw) {
  auto* ctx = reinterpret_cast<BmpConvertCtx*>(pDraw->pUser);
  if (!ctx) return 0;

  const uint8_t* pixels = reinterpret_cast<uint8_t*>(pDraw->pPixels);
  const int stride = pDraw->iWidth;
  const int validW = pDraw->iWidthUsed;
  const int blockH = pDraw->iHeight;
  const int blockX = pDraw->x;
  const int blockY = pDraw->y;

  // Copy block pixels into MCU row buffer
  for (int r = 0; r < blockH && r < MAX_MCU_HEIGHT; r++) {
    const int copyW = (blockX + validW <= ctx->srcWidth) ? validW : (ctx->srcWidth - blockX);
    if (copyW <= 0) continue;
    memcpy(ctx->mcuBuf + r * ctx->srcWidth + blockX, pixels + r * stride, copyW);
  }

  // Wait for the last MCU column before processing any rows
  if (blockX + validW < ctx->srcWidth) return 1;

  // Process each complete source row in this MCU row.
  // Clamp to MAX_MCU_HEIGHT so srcRow never indexes past the populated mcuBuf rows.
  const int safeEndRow = blockY + std::min(blockH, MAX_MCU_HEIGHT);

  for (int y = blockY; y < safeEndRow && y < ctx->srcHeight; y++) {
    if (!ctx->bmp->addRow(ctx->mcuBuf + (y - blockY) * ctx->srcWidth)) return 0;
  }
  return 1;
}

// Scans JPEG markers for SOF2 (progressive DCT) — JPEGDEC only handles baseline/sequential.
static bool isProgressiveJpeg(FsFile& file) {
  file.seek(0);
  uint8_t buf[2];
  if (file.read(buf, 2) != 2 || buf[0] != 0xFF || buf[1] != 0xD8) {
    file.seek(0);
    return false;
  }
  while (file.available() >= 2) {
    uint8_t b;
    if (file.read(&b, 1) != 1 || b != 0xFF) break;
    // skip fill bytes (JPEG allows 0xFF padding before a marker byte)
    do {
      if (file.read(&b, 1) != 1) {
        file.seek(0);
        return false;
      }
    } while (b == 0xFF);
    const uint8_t marker = b;
    if (marker == 0xC2) {
      LOG_DBG("JPG", "Detected progressive JPEG (SOF2)");
      file.seek(0);
      return true;
    }
    if (marker == 0xC0 || marker == 0xC1 || marker == 0xC3) {
      file.seek(0);
      return false;
    }
    if (marker == 0xD9) break;
    if (file.read(buf, 2) != 2) break;
    const int segLen = (static_cast<int>(buf[0]) << 8) | buf[1];
    if (segLen < 2 || !file.seek(file.position() + segLen - 2)) break;
  }
  file.seek(0);
  return false;
}

}  // namespace

// Internal implementation with configurable target size and bit depth
bool JpegToBmpConverter::jpegFileToBmpStreamInternal(FsFile& jpegFile, Print& bmpOut, int targetWidth, int targetHeight,
                                                     bool oneBit, bool crop, bool adaptiveContain, bool imageLevels) {
  if (ESP.getFreeHeap() < MIN_FREE_HEAP) {
    LOG_ERR("JPG", "Not enough heap for JPEG decoder (%u free, need %u)", ESP.getFreeHeap(), MIN_FREE_HEAP);
    return false;
  }

  // Without the full decode (needs PSRAM), progressive JPEGs (SOF2) must use JPEG_SCALE_EIGHTH, the only mode
  // safe with the MCU_SKIP patch. The custom scaler then brings that to the target dimensions.
  const bool progressive = isProgressiveJpeg(jpegFile);

  GrayPicture picture;
  if (progressive) decodeProgressiveJpeg(jpegFile, targetWidth, targetHeight, picture);

  s_jpegFile = &jpegFile;

  const auto jpeg = makeUniqueNoThrow<JPEGDEC>();
  if (!jpeg) {
    LOG_ERR("JPG", "OOM: JPEG decoder");
    return false;
  }

  int rc = jpeg->open("", bmpJpegOpen, bmpJpegClose, bmpJpegRead, bmpJpegSeek, bmpDrawCallback);
  if (rc != 1) {
    LOG_ERR("JPG", "JPEG open failed (err=%d)", jpeg->getLastError());
    return false;
  }

  const ScopedCleanup cleanup{[&jpeg]() { jpeg->close(); }};

  const int srcWidth = jpeg->getWidth();
  const int srcHeight = jpeg->getHeight();

  constexpr int MAX_IMAGE_WIDTH = 2048;
  constexpr int MAX_IMAGE_HEIGHT = 3072;

  // Phone photos (4032x3024) are past that: a baseline JPEG then decodes at 1/2 or 1/4 size,
  // which JPEGDEC does inside the IDCT, so the buffers below stay within the old bounds.
  int shift = progressive ? 3 : 0;
  while (shift < 2 && ((srcWidth >> shift) > MAX_IMAGE_WIDTH || (srcHeight >> shift) > MAX_IMAGE_HEIGHT)) ++shift;
  if (srcWidth <= 0 || srcHeight <= 0 || (srcWidth >> shift) > MAX_IMAGE_WIDTH ||
      (srcHeight >> shift) > MAX_IMAGE_HEIGHT) {
    LOG_DBG("JPG", "Image too large or invalid (%dx%d), max supported: %dx%d", srcWidth, srcHeight, MAX_IMAGE_WIDTH,
            MAX_IMAGE_HEIGHT);
    return false;
  }

  const int effectiveSrcW = picture.pixels ? picture.width : (srcWidth + (1 << shift) - 1) >> shift;
  const int effectiveSrcH = picture.pixels ? picture.height : (srcHeight + (1 << shift) - 1) >> shift;
  constexpr int DECODE_FLAGS[] = {0, JPEG_SCALE_HALF, JPEG_SCALE_QUARTER, JPEG_SCALE_EIGHTH};

  GrayBmpWriter bmp;
  if (!bmp.begin(bmpOut, effectiveSrcW, effectiveSrcH, targetWidth, targetHeight,
                 {.oneBit = oneBit,
                  .crop = crop,
                  .adaptiveContain = adaptiveContain,
                  .imageLevels = imageLevels,
                  .smoothUpscale = progressive})) {
    return false;
  }

  if (picture.pixels) {
    for (int y = 0; y < picture.height; ++y) {
      if (!bmp.addRow(picture.pixels.get() + static_cast<size_t>(y) * picture.width)) break;
    }
    return bmp.finish();
  }

  const auto mcuRows = makeUniqueNoThrow<uint8_t[]>(static_cast<size_t>(MAX_MCU_HEIGHT) * effectiveSrcW);
  if (!mcuRows) {
    LOG_ERR("JPG", "OOM: MCU rows of %d pixels", effectiveSrcW);
    return false;
  }
  BmpConvertCtx ctx{&bmp, effectiveSrcW, effectiveSrcH, mcuRows.get()};
  jpeg->setPixelType(EIGHT_BIT_GRAYSCALE);
  jpeg->setUserPointer(&ctx);
  if (jpeg->decode(0, 0, DECODE_FLAGS[shift]) != 1) {
    // Include the image shape so a one-off decode failure can be triaged from the log without the file.
    LOG_ERR("JPG", "JPEG decode failed (err=%d, %dx%d, %s)", jpeg->getLastError(), srcWidth, srcHeight,
            progressive ? "progressive" : "baseline");
    return false;
  }
  return bmp.finish();
}

// Core function: Convert JPEG file to 2-bit BMP (uses default target size)
bool JpegToBmpConverter::jpegFileToBmpStream(FsFile& jpegFile, Print& bmpOut, bool crop, bool imageLevels) {
  // Use runtime display dimensions (swapped for portrait cover sizing)
  const int targetWidth = display.getDisplayHeight();
  const int targetHeight = display.getDisplayWidth();
  return jpegFileToBmpStreamInternal(jpegFile, bmpOut, targetWidth, targetHeight, false, crop, false, imageLevels);
}

// Convert to 1-bit BMP (black and white only, no grays) for fast home screen rendering
bool JpegToBmpConverter::jpegFileTo1BitBmpStreamWithSize(FsFile& jpegFile, Print& bmpOut, int targetMaxWidth,
                                                         int targetMaxHeight, bool adaptiveContain) {
  return jpegFileToBmpStreamInternal(jpegFile, bmpOut, targetMaxWidth, targetMaxHeight, true, true, adaptiveContain);
}
