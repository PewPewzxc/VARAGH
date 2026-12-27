#pragma once
#include <Arduino.h>
#include <EInkDisplay.h>

class HalDisplay {
 public:
  using GrayscaleMode = freeink::GrayscaleMode;
  using GrayscaleCapabilities = freeink::GrayscaleCapabilities;
  GrayscaleCapabilities grayscaleCapabilities(GrayscaleMode mode = GrayscaleMode::Overlay) const;
  // Constructor with pin configuration
  HalDisplay();

  // Destructor
  ~HalDisplay();

  // Refresh modes
  enum RefreshMode {
    FULL_REFRESH,  // Full refresh with complete waveform
    HALF_REFRESH,  // Half refresh (1720ms) - balanced quality and speed
    FAST_REFRESH   // Fast refresh using custom LUT
  };

  bool displayGrayscaleBase(GrayscaleMode mode, RefreshMode fallback, bool turnOffScreen = false);

  // Pass seamless=true on any path where the panel already shows the
  // content it should after begin() returns (silent reboot's popup,
  // sleep-wake with a restored buffer). Skips the wakeup-gated
  // requestResync() and defuses the SDK's X3 _x3InitialFullSyncsRemaining
  // counter; otherwise the first two paints get promoted to FULL
  // (~770ms each on X3).
  void begin(bool seamless = false);

  // Display dimensions
  static constexpr uint16_t DISPLAY_WIDTH = EInkDisplay::DISPLAY_WIDTH;
  static constexpr uint16_t DISPLAY_HEIGHT = EInkDisplay::DISPLAY_HEIGHT;
  static constexpr uint16_t DISPLAY_WIDTH_BYTES = DISPLAY_WIDTH / 8;
  static constexpr uint32_t BUFFER_SIZE = DISPLAY_WIDTH_BYTES * DISPLAY_HEIGHT;

  // Frame buffer operations
  void clearScreen(uint8_t color = 0xFF) const;
  void drawImage(const uint8_t* imageData, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                 bool fromProgmem = false) const;
  void drawImageTransparent(const uint8_t* imageData, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                            bool fromProgmem = false) const;

  void displayBuffer(RefreshMode mode = RefreshMode::FAST_REFRESH, bool turnOffScreen = false);
  // While on, a fast displayBuffer() never waits for the panel, so touches are read and the next
  // screen is drawn during the ~0.5 s refresh. The driver keeps a copy of the frame being shown; a
  // frame drawn while the panel is busy stays in the framebuffer, where a newer one replaces it.
  // Call finishDeferredRefresh() once refreshBusy() is false; true = it started the waiting frame.
  void setDeferredRefresh(bool enabled) { deferRefresh_ = enabled; }
  bool refreshBusy() { return einkDisplay.refreshBusy(); }
  bool finishDeferredRefresh();
  // Persistently invert panel output while leaving framebuffer drawing in its
  // normal logical colors.
  void setInverted(bool inverted);
  // Non-blocking refresh (shadow-free): starts the panel waveform and returns
  // while the panel refreshes on its own. The framebuffer must stay untouched
  // until waitRefreshComplete(), and the caller must rebuild the differential
  // baseline before the next differential update (the tiled grayscale cleanup
  // does). Panels without deferral fall back to a blocking refresh.
  void displayBufferAsync(RefreshMode mode = RefreshMode::FAST_REFRESH);
  // Block until a pending deferred refresh, and a frame waiting behind it, completes (no-op when none is).
  void waitRefreshComplete();
  // True when displayBufferAsync() genuinely overlaps (panel driver defers);
  // false where it falls back to a blocking refresh.
  bool supportsAsyncRefresh() const;
  // True when the normal async refresh is equivalent to the panel's grayscale
  // base pass. X3 has a dedicated grayscale waveform and must stay blocking.
  bool supportsAsyncGrayscaleBase() const;
  void refreshDisplay(RefreshMode mode = RefreshMode::FAST_REFRESH, bool turnOffScreen = false);
  bool isInverted() const;

  // True while a book page is presented: X4 Pro / X4 Classic panels then draw
  // text and its gray edges in one refresh, and skip the cleaning flash before
  // the first menu or pop-up over it. Other panels ignore it. Returns the old value.
  bool setReaderRefresh(bool reading);
  // True when the last thing drawn, also before a deep sleep, was a complete
  // black-and-white frame: no gray picture or edges, no inverted colours.
  bool lastPaintWasPlain() const { return lastPaintPlain_ && !isInverted(); }

  // Power management
  void deepSleep();
  // Let the panel controller drop its analog/clock domains between refreshes.
  // Waits for any in-flight refresh first; the next refresh powers back up.
  void controllerIdle();

  // Access to frame buffer
  uint8_t* getFrameBuffer() const;

  // Lend the framebuffer's ~48 KB STORAGE to a memory-hungry phase (chapter
  // builds) without freeing it: the allocation never moves, so repeated loans
  // cannot fragment the heap (free+realloc measurably did). No display calls
  // between lend and return; the panel keeps its last refreshed image. The
  // buffer comes back white — redraw fully. Returns nullptr if already lent.
  uint8_t* lendFrameBufferStorage(uint32_t* sizeOut);
  void returnFrameBufferStorage();

  // X3 grayscale preconditioning (OEM "AA-pre-BW(mid)" settle pass), windowed
  // to the gray region in physical panel coordinates (no-arg = full frame).
  // Call after the BW base frame is displayed and before the grayscale planes
  // are written; no-op on X4. See EInkDisplay::preconditionGrayscale.
  void preconditionGrayscale();
  void preconditionGrayscale(uint16_t x, uint16_t y, uint16_t w, uint16_t h);

  // Display the framebuffer as the base frame for a grayscale overlay that
  // follows. X3 uses the OEM differential base waveform ("AA-pre-BW(mid)");
  // other panels display normally with `fallback` mode (previous behavior).
  // Forces the same X3 resync that displayBuffer(HALF)/displayBuffer(FULL) do
  // whenever `fallback` isn't FAST_REFRESH, so a HALF/FULL caller gets a clean
  // base instead of ghosting through the differential waveform.
  void displayGrayscaleBase(RefreshMode fallback = HALF_REFRESH, bool turnOffScreen = false);

  void copyGrayscaleBuffers(const uint8_t* lsbBuffer, const uint8_t* msbBuffer);
  void copyGrayscaleLsbBuffers(const uint8_t* lsbBuffer);
  void copyGrayscaleMsbBuffers(const uint8_t* msbBuffer);
  void cleanupGrayscaleBuffers(const uint8_t* bwBuffer);

  void displayGrayBuffer(bool turnOffScreen = false);

  // Tiled grayscale: stream one band of a plane (lsbPlane selects LSB/MSB RAM)
  // straight to the controller; supportsStripGrayscale() gates the path. See
  // EInkDisplay::writeGrayscalePlaneStrip.
  void writeGrayscalePlaneStrip(bool lsbPlane, const uint8_t* rows, uint16_t yStart, uint16_t numRows);
  // Firmware policy for the reader's extra white-image refresh.
  bool shouldSkipImageBlanking() const;
  bool supportsStripGrayscale() const;

  // Runtime geometry passthrough
  // Faster panel link. The Xteink board profiles drive every display
  // controller at 10 MHz; the SSD1677 datasheet (Table 12-1) rates writes up
  // to 20 MHz, which halves the time each frame spends on the wire. Offered
  // only on SSD1677 panels; other controllers keep the profile clock.
  static constexpr uint32_t FAST_LINK_SPI_HZ = 20000000;
  bool supportsFastLink() const;
  bool fastLinkEnabled() const;
  // Switch between frames only (callers hold the render lock).
  void setFastLink(bool enabled);

  // Microseconds spent in panel calls (SPI transfers, waveform waits) since
  // boot, wrapping. The speed log subtracts two readings to split a page
  // turn into drawing and panel time.
  static uint32_t panelTimeUs() { return panelTimeUs_; }

  // Screen refreshes since boot by kind, one wrapping byte each:
  // bits 0-7 fast, 8-15 half, 16-23 full, 24-31 grayscale passes. The speed
  // log subtracts two readings to say which refreshes a page turn used.
  static uint32_t refreshCounts() { return refreshCounts_; }
  // Control Center "Refresh screen": the next update clears ghosting.
  void fullRefreshNext() { fullRefreshNext_ = true; }

  // Keep the picture on the panel as it is while screens close behind it (Home key):
  // nothing is shown for up to `ms`, so it cannot stick; 0 lets go at once.
  void holdRefresh(const uint32_t ms) {
    holdUntilMs_ = ms == 0 ? 0 : millis() + ms;
    if (ms != 0) framePending_ = false;
  }
  bool refreshHeld() const { return holdUntilMs_ != 0 && static_cast<int32_t>(holdUntilMs_ - millis()) > 0; }

  // Power hooks the driver fires around long panel BUSY waits, i.e. while a
  // refresh waveform runs and the CPU only waits (see EpdBus::setBusyWaitHooks).
  void setPanelWaitHooks(void (*beginHook)(), void (*endHook)());

  uint16_t getDisplayWidth() const;
  uint16_t getDisplayHeight() const;
  uint16_t getDisplayWidthBytes() const;
  uint32_t getBufferSize() const;

 private:
  EInkDisplay einkDisplay;
  uint32_t baseSpiHz_ = 0;  // board-profile display clock, captured in begin()
  static uint32_t panelTimeUs_;
  static uint32_t refreshCounts_;
  bool fullRefreshNext_ = false;
  bool deferRefresh_ = false;
  bool readerRefresh_ = false;
  uint32_t holdUntilMs_ = 0;
  bool framePending_ = false;  // the framebuffer holds a deferred frame the panel has not been given yet
  bool grayOnPanel_ = true;  // the next black-and-white frame must clear gray first (unknown at start)
  void countRefresh(RefreshMode mode);
  void countGrayscale() {
    grayOnPanel_ = true;
    framePending_ = false;
    refreshCounts_ += 1u << 24;
    lastPaintPlain_ = false;
  }
  static bool lastPaintPlain_;
};

extern HalDisplay display;
