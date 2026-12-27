#pragma once

#include <HalStorage.h>
#include <Memory.h>

struct GrayPicture {
  HeapByteBuffer pixels;
  int width = 0;
  int height = 0;
};

// JPEGDEC reads only the first scan of a progressive JPEG, which gives an eighth of its size. On boards with
// PSRAM this decodes every scan at 1/1, 1/2 or 1/4 size, the smallest that still covers the target (smaller
// when memory is short). False for other JPEGs, without PSRAM and on any error: nothing was
// drawn, so the caller can still use JPEGDEC. Moves the file position.
bool decodeProgressiveJpeg(FsFile& file, int targetWidth, int targetHeight, GrayPicture& out);
