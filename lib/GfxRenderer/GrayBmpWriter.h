#pragma once

#include <Print.h>

#include <cstdint>
#include <memory>

#include "BitmapHelpers.h"

// Scales a gray picture that arrives row by row and writes it as a dithered 1-bit or 2-bit BMP.
// The cover converters for JPEG and PNG share it.
class GrayBmpWriter {
 public:
  struct Options {
    bool oneBit = false;
    bool crop = true;              // fill the target and cut the overhang (CSS object-fit: cover)
    bool adaptiveContain = false;  // show the whole picture instead when its shape is far from the target's
    bool imageLevels = false;
    bool smoothUpscale = false;  // blend neighbours when both axes are enlarged
  };

  bool begin(Print& out, int srcWidth, int srcHeight, int targetWidth, int targetHeight, const Options& options);
  // Takes the source rows from top to bottom, srcWidth gray bytes each. False once a write failed.
  bool addRow(const uint8_t* gray);
  // Writes the rows still open. False when the BMP is incomplete.
  bool finish();

 private:
  void addSmoothRow(const uint8_t* gray);
  void writeRow(const uint8_t* gray);

  Print* out = nullptr;
  int srcWidth = 0;
  int srcHeight = 0;
  int outWidth = 0;
  int outHeight = 0;
  int bytesPerRow = 0;
  bool scaling = false;
  bool smooth = false;
  bool failed = false;

  // Source position of the output pixels, 16.16.
  uint32_t scaleX = 0;
  uint32_t scaleY = 0;
  uint32_t offsetX = 0;
  uint32_t offsetY = 0;

  int srcY = 0;
  int outY = 0;
  std::unique_ptr<uint8_t[]> packedRow;
  std::unique_ptr<uint8_t[]> grayRows;  // the row to write; smooth scaling keeps two source rows after it
  std::unique_ptr<uint32_t[]> sums;     // outWidth sums, then outWidth sample counts
  uint8_t* previousRow = nullptr;
  uint8_t* currentRow = nullptr;
  std::unique_ptr<AtkinsonDitherer> ditherer;
  std::unique_ptr<Atkinson1BitDitherer> oneBitDitherer;
};
