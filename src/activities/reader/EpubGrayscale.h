#pragma once

#include <cstddef>
#include <cstdint>

class GfxRenderer;
class Page;

namespace EpubGrayscale {
constexpr int GRAYSCALE_STRIP_ROWS = 80;

// Preserves the live BW buffer and existing controller synchronization. False
// leaves the caller responsible for its existing BW-snapshot fallback.
// readyLsb/readyMsb: the text's gray planes when they are already drawn (full panel size).
// wholePlanes: a refresh is running, or the page is only staged; draw each gray plane in one go if memory allows.
bool runTiledGrayscalePass(GfxRenderer& renderer, const Page& page, int fontId, int marginLeft, int marginTop,
                           bool foregroundBlack, bool needsTextGrayscale, bool needsImageGrayscale, uint8_t* scratch,
                           size_t scratchSize, bool wholePlanes, const uint8_t* readyLsb = nullptr,
                           const uint8_t* readyMsb = nullptr);
}  // namespace EpubGrayscale
