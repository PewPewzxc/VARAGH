#include "ProgressiveJpeg.h"

#ifdef BOARD_HAS_PSRAM

#include <Arduino.h>
#include <Logging.h>

#include <algorithm>

#include "lowzag.h"

namespace {

struct Decode {
  FsFile& file;
  GrayPicture& out;
  int rows = 0;
  uint32_t lastYieldMs = millis();
};

int readInput(void* user, uint8_t* buffer, size_t size) {
  return static_cast<Decode*>(user)->file.read(buffer, size);
}

void writeRow(void* user, int y, int width, const uint8_t* rgb) {
  auto& decode = *static_cast<Decode*>(user);
  if (width != decode.out.width || y != decode.rows || y >= decode.out.height) return;
  ++decode.rows;
  uint8_t* row = decode.out.pixels.get() + static_cast<size_t>(y) * width;
  for (int x = 0; x < width; ++x, rgb += 3) row[x] = (77 * rgb[0] + 150 * rgb[1] + 29 * rgb[2]) >> 8;
}

int yieldNow(void* user) {
  auto& decode = *static_cast<Decode*>(user);
  if (millis() - decode.lastYieldMs >= 250U) {
    delay(1);
    decode.lastYieldMs = millis();
  }
  return 0;
}

}  // namespace

bool decodeProgressiveJpeg(FsFile& file, const int targetWidth, const int targetHeight, GrayPicture& out) {
  constexpr size_t MAX_MEMORY = 4 * 1024 * 1024;
  constexpr size_t PSRAM_RESERVE = 1024 * 1024;
  constexpr size_t MAX_HEADER_BYTES = 64 * 1024;
  const auto pool = byteHeapSnapshot(MemoryPool::Psram);
  if (pool.free <= PSRAM_RESERVE) return false;
  const size_t budget = std::min(MAX_MEMORY, pool.free - PSRAM_RESERVE);

  Decode decode{file, out};
  lowzag_cfg_t options{};
  options.struct_size = sizeof(options);
  options.target_w = targetWidth;
  options.target_h = targetHeight;
  options.read = readInput;
  options.read_ctx = &decode;
  options.row = writeRow;
  options.row_ctx = &decode;
  options.alloc = [](void*, size_t size) -> void* {
    return makeAlignedByteBufferNoThrow(size, MemoryPool::Psram).release();
  };
  options.free = [](void*, void* ptr) { HeapByteBuffer owner(static_cast<uint8_t*>(ptr)); };
  options.cancel = yieldNow;
  options.cancel_ctx = &decode;

  {
    // The size is known from the frame header; metadata longer than this ahead of it is left to JPEGDEC.
    const auto header = makePsramByteBufferNoThrow(MAX_HEADER_BYTES);
    if (!header || !file.seek(0)) return false;
    const int headerSize = file.read(header.get(), MAX_HEADER_BYTES);
    if (headerSize <= 0) return false;

    // Two passes: the first gives the picture size, which leaves the decoder less memory; with that limit it
    // may choose a smaller scale. 1/8 is no better than JPEGDEC.
    lowzag_estimate_t estimate{};
    estimate.struct_size = sizeof(estimate);
    options.mem_limit = 0;
    if (lowzag_estimate(&options, header.get(), headerSize, &estimate) != LOWZAG_OK) return false;
    const size_t fixedBytes = static_cast<size_t>(estimate.out_w) * estimate.out_h + estimate.working_bytes;
    if (fixedBytes >= budget) return false;
    options.mem_limit = budget - fixedBytes;
    if (lowzag_estimate(&options, header.get(), headerSize, &estimate) != LOWZAG_OK || estimate.scale > 4) return false;
    out.width = estimate.out_w;
    out.height = estimate.out_h;
    out.pixels = makePsramByteBufferNoThrow(static_cast<size_t>(out.width) * out.height);
  }
  if (!out.pixels) return false;

  lowzag_info_t info{};
  info.struct_size = sizeof(info);
  const auto status = file.seek(0) ? lowzag_decode(&options, &info) : LOWZAG_ERR_IO;
  if (status != LOWZAG_OK || decode.rows != out.height) {
    LOG_ERR("JPG", "Progressive decode failed (%d), using the 1/8 size one", static_cast<int>(status));
    out.pixels.reset();
    return false;
  }
  LOG_DBG("JPG", "Progressive JPEG decoded at %dx%d", out.width, out.height);
  return true;
}

#else

bool decodeProgressiveJpeg(FsFile&, int, int, GrayPicture&) { return false; }

#endif
