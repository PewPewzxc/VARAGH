#include "GrayBmpWriter.h"

#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace {

constexpr uint32_t FP_ONE = 1UL << 16;

void write16(Print& out, const uint16_t value) {
  out.write(value & 0xFF);
  out.write((value >> 8) & 0xFF);
}

void write32(Print& out, const uint32_t value) {
  write16(out, value & 0xFFFF);
  write16(out, value >> 16);
}

void writeHeader(Print& out, const int width, const int height, const int bits, const int bytesPerRow) {
  const uint32_t colors = 1U << bits;
  const uint32_t pixelOffset = 14 + 40 + colors * 4;
  const uint32_t imageSize = bytesPerRow * height;

  out.write('B');
  out.write('M');
  write32(out, pixelOffset + imageSize);
  write32(out, 0);  // Reserved
  write32(out, pixelOffset);

  write32(out, 40);  // BITMAPINFOHEADER
  write32(out, width);
  write32(out, -height);  // Negative height = top-down bitmap
  write16(out, 1);        // Color planes
  write16(out, bits);
  write32(out, 0);  // BI_RGB (no compression)
  write32(out, imageSize);
  write32(out, 2835);  // xPixelsPerMeter (72 DPI)
  write32(out, 2835);  // yPixelsPerMeter (72 DPI)
  write32(out, colors);
  write32(out, colors);

  for (uint32_t i = 0; i < colors; i++) write32(out, i * 255 / (colors - 1) * 0x010101);  // black to white
}

uint32_t perOutputPixel(const uint64_t sourceSpan, const int outPixels) {
  return static_cast<uint32_t>(std::clamp<uint64_t>(sourceSpan / outPixels, 1, UINT32_MAX));
}

// More than 18% away from the target's shape.
bool shapeDiffers(const int srcWidth, const int srcHeight, const int targetWidth, const int targetHeight) {
  const int64_t source = static_cast<int64_t>(srcWidth) * targetHeight;
  const int64_t target = static_cast<int64_t>(targetWidth) * srcHeight;
  return std::abs(source - target) * 100 > target * 18;
}

}  // namespace

bool GrayBmpWriter::begin(Print& output, const int sourceWidth, const int sourceHeight, const int targetWidth,
                          const int targetHeight, const Options& options) {
  out = &output;
  srcWidth = sourceWidth;
  srcHeight = sourceHeight;
  if (srcWidth <= 0 || srcHeight <= 0 || targetWidth <= 0 || targetHeight <= 0) return false;

  uint64_t spanX = static_cast<uint64_t>(srcWidth) << 16;
  uint64_t spanY = static_cast<uint64_t>(srcHeight) << 16;
  if (options.crop &&
      !(options.adaptiveContain && shapeDiffers(srcWidth, srcHeight, targetWidth, targetHeight))) {
    // Scale to fill the requested box and sample a centered part of the source.
    outWidth = targetWidth;
    outHeight = targetHeight;
    const uint64_t cropX = std::min(spanX, (static_cast<uint64_t>(targetWidth) * srcHeight << 16) / targetHeight);
    const uint64_t cropY = std::min(spanY, (static_cast<uint64_t>(targetHeight) * srcWidth << 16) / targetWidth);
    offsetX = static_cast<uint32_t>((spanX - cropX) / 2);
    offsetY = static_cast<uint32_t>((spanY - cropY) / 2);
    spanX = cropX;
    spanY = cropY;
  } else {
    const float scale =
        std::min(static_cast<float>(targetWidth) / srcWidth, static_cast<float>(targetHeight) / srcHeight);
    outWidth = std::max(1, static_cast<int>(srcWidth * scale));
    outHeight = std::max(1, static_cast<int>(srcHeight * scale));
  }
  scaleX = perOutputPixel(spanX, outWidth);
  scaleY = perOutputPixel(spanY, outHeight);
  scaling = srcWidth != outWidth || srcHeight != outHeight || offsetX != 0 || offsetY != 0;
  smooth = options.smoothUpscale && scaling && scaleX <= FP_ONE && scaleY <= FP_ONE;

  const int bits = options.oneBit ? 1 : 2;
  bytesPerRow = (outWidth * bits + 31) / 32 * 4;
  packedRow = makeUniqueNoThrow<uint8_t[]>(bytesPerRow);
  grayRows = makeUniqueNoThrow<uint8_t[]>(static_cast<size_t>(outWidth) * (smooth ? 3 : 1));
  bool ready = packedRow && grayRows;
  if (ready && smooth) {
    previousRow = grayRows.get() + outWidth;
    currentRow = previousRow + outWidth;
  } else if (ready && scaling) {
    sums = makeUniqueNoThrow<uint32_t[]>(static_cast<size_t>(outWidth) * 2);
    ready = sums != nullptr;
    if (ready) std::fill_n(sums.get(), outWidth * 2, 0U);
  }
  if (options.oneBit) {
    oneBitDitherer = makeUniqueNoThrow<Atkinson1BitDitherer>(outWidth);
    ready = ready && oneBitDitherer && oneBitDitherer->isValid();
  } else {
    ditherer = makeUniqueNoThrow<AtkinsonDitherer>(outWidth, options.imageLevels);
    ready = ready && ditherer && ditherer->isValid();
  }
  if (!ready) {
    LOG_ERR("BMP", "OOM: scaling %dx%d to %dx%d", srcWidth, srcHeight, outWidth, outHeight);
    return false;
  }

  writeHeader(*out, outWidth, outHeight, bits, bytesPerRow);
  return true;
}

void GrayBmpWriter::writeRow(const uint8_t* gray) {
  memset(packedRow.get(), 0, bytesPerRow);
  if (oneBitDitherer) {
    for (int x = 0; x < outWidth; x++) packedRow[x / 8] |= oneBitDitherer->processPixel(gray[x], x) << (7 - x % 8);
    oneBitDitherer->nextRow();
  } else {
    for (int x = 0; x < outWidth; x++) packedRow[x / 4] |= ditherer->processPixel(gray[x], x) << (6 - x % 4 * 2);
    ditherer->nextRow();
  }
  // A full card must fail the conversion: a short file would be kept as the cover.
  if (out->write(packedRow.get(), bytesPerRow) != static_cast<size_t>(bytesPerRow)) failed = true;
  outY++;
}

bool GrayBmpWriter::addRow(const uint8_t* gray) {
  const int y = srcY++;
  if (failed || outY >= outHeight) return !failed;
  if (smooth) {
    addSmoothRow(gray);
    return !failed;
  }
  if (!scaling) {
    writeRow(gray);
    return !failed;
  }

  const uint64_t rowEnd = static_cast<uint64_t>(y + 1) << 16;
  if (rowEnd <= offsetY) return true;

  // Area average: every source pixel counts.
  uint32_t* counts = sums.get() + outWidth;
  for (int x = 0; x < outWidth; x++) {
    const uint64_t start = offsetX + static_cast<uint64_t>(x) * scaleX;
    const int first = std::min(srcWidth - 1, static_cast<int>(start >> 16));
    const int end = std::max(first + 1, std::min(srcWidth, static_cast<int>((start + scaleX) >> 16)));
    uint32_t sum = 0;
    for (int i = first; i < end; i++) sum += gray[i];
    sums[x] += sum;
    counts[x] += end - first;
  }

  // One source row can finish several output rows when enlarging; they repeat the same sums.
  const auto nextRowStart = [this] { return offsetY + static_cast<uint64_t>(outY + 1) * scaleY; };
  if (rowEnd < nextRowStart()) return true;
  for (int x = 0; x < outWidth; x++) grayRows[x] = sums[x] / counts[x];
  while (outY < outHeight && rowEnd >= nextRowStart()) writeRow(grayRows.get());
  std::fill_n(sums.get(), outWidth * 2, 0U);
  return !failed;
}

void GrayBmpWriter::addSmoothRow(const uint8_t* gray) {
  const int y = srcY - 1;
  std::swap(previousRow, currentRow);
  for (int x = 0; x < outWidth; x++) {
    const uint64_t position = offsetX + static_cast<uint64_t>(x) * scaleX;
    const int x0 = std::min(srcWidth - 1, static_cast<int>(position >> 16));
    const int x1 = std::min(srcWidth - 1, x0 + 1);
    const uint32_t part = position & (FP_ONE - 1);
    currentRow[x] = static_cast<uint8_t>((gray[x0] * (FP_ONE - part) + gray[x1] * part) >> 16);
  }

  while (outY < outHeight) {
    const uint64_t position = offsetY + static_cast<uint64_t>(outY) * scaleY;
    const int y0 = std::min(srcHeight - 1, static_cast<int>(position >> 16));
    const int y1 = std::min(srcHeight - 1, y0 + 1);
    if (y1 > y) break;
    const uint8_t* row0 = y0 == y ? currentRow : previousRow;
    const uint8_t* row1 = y1 == y ? currentRow : previousRow;
    const uint32_t part = position & (FP_ONE - 1);
    for (int x = 0; x < outWidth; x++) {
      grayRows[x] = static_cast<uint8_t>((row0[x] * (FP_ONE - part) + row1[x] * part) >> 16);
    }
    writeRow(grayRows.get());
  }
}

bool GrayBmpWriter::finish() {
  if (!failed && outY < outHeight) {
    LOG_ERR("BMP", "Incomplete picture: %d/%d rows", outY, outHeight);
    return false;
  }
  return !failed;
}
